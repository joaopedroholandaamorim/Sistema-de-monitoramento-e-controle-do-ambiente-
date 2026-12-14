#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "log_colors.h"
#include "mqtt_client.h"
#include "mqtt_publisher.h"
#include "sensor_json.h"
#include "app_config.h"

static const char *TAG = "MQTT";

static esp_mqtt_client_handle_t s_client;
static volatile bool s_connected;

/* ---- Assinaturas (tópico -> callback) ---- */
#define MQTT_MAX_SUBSCRIPTIONS  4
#define MQTT_RX_BUF_SIZE        256     // maior payload recebido aceito (bytes)

typedef struct { const char *topic; int qos; mqtt_message_cb_t cb; } mqtt_sub_t;
static mqtt_sub_t s_subs[MQTT_MAX_SUBSCRIPTIONS];
static volatile int s_sub_count;

/* Remontagem de mensagens fragmentadas (o tópico só vem no 1º fragmento) */
static char s_rx_buf[MQTT_RX_BUF_SIZE];
static int  s_rx_sub = -1;

static int find_sub(const char *topic, int topic_len)
{
    for (int i = 0; i < s_sub_count; i++) {
        if ((int)strlen(s_subs[i].topic) == topic_len && strncmp(s_subs[i].topic, topic, topic_len) == 0) return i;
    }
    return -1;
}

static void subscribe_one(const mqtt_sub_t *sub)
{
    if (esp_mqtt_client_subscribe_single(s_client, sub->topic, sub->qos) < 0) {
        ESP_LOGE(TAG, "Falha ao assinar %s", sub->topic);
    } else {
        LOGC_I(LOGC_CYAN, TAG, "Assinado: %s (QoS %d)", sub->topic, sub->qos);
    }
}

static void mqtt_event_handler(void *args, esp_event_base_t base, int32_t event_id, void *event_data)
{
    esp_mqtt_event_handle_t ev = (esp_mqtt_event_handle_t)event_data;

    switch ((esp_mqtt_event_id_t)event_id) {
    case MQTT_EVENT_CONNECTED:
        s_connected = true;
        LOGC_I(LOGC_CYAN, TAG, "Conectado ao broker %s:%d (evento tratado no Core %d)",
                 MQTT_BROKER_HOST, MQTT_BROKER_PORT, (int)xPortGetCoreID());
        // reassina a cada conexão (necessário com sessão limpa; inofensivo com sessão persistente)
        for (int i = 0; i < s_sub_count; i++) subscribe_one(&s_subs[i]);
        break;

    case MQTT_EVENT_DATA:
        if (ev->current_data_offset == 0) {                     // 1º (ou único) fragmento
            s_rx_sub = ev->topic ? find_sub(ev->topic, ev->topic_len) : -1;
        }
        if (s_rx_sub < 0) break;                                 // tópico sem assinante: ignora
        if (ev->total_data_len >= MQTT_RX_BUF_SIZE ||
            ev->current_data_offset + ev->data_len > ev->total_data_len) {
            ESP_LOGW(TAG, "Mensagem em %s grande demais (%d bytes) -> descartada",
                     s_subs[s_rx_sub].topic, ev->total_data_len);
            s_rx_sub = -1;
            break;
        }
        memcpy(s_rx_buf + ev->current_data_offset, ev->data, ev->data_len);
        if (ev->current_data_offset + ev->data_len == ev->total_data_len) {   // mensagem completa
            s_rx_buf[ev->total_data_len] = '\0';
            s_subs[s_rx_sub].cb(s_subs[s_rx_sub].topic, s_rx_buf, ev->total_data_len);
            s_rx_sub = -1;
        }
        break;

    case MQTT_EVENT_DISCONNECTED:
        s_connected = false;
        ESP_LOGW(TAG, "Desconectado do broker (reconexão automática ativa)");
        break;

    case MQTT_EVENT_ERROR:
        if (ev && ev->error_handle) {
            if (ev->error_handle->error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED) {
                int code = (int)ev->error_handle->connect_return_code;
                ESP_LOGE(TAG, "Broker recusou a conexão (codigo=%d)%s", code,
                         (code == 4 || code == 5) ? " -> confira MQTT_USERNAME/MQTT_PASSWORD em app_config.h" : "");
            } else if (ev->error_handle->error_type == MQTT_ERROR_TYPE_TCP_TRANSPORT) {
                ESP_LOGE(TAG, "Falha de rede até %s:%d -> confira IP/porta do broker e firewall",
                         MQTT_BROKER_HOST, MQTT_BROKER_PORT);
            }
        }
        break;

    default:
        break;
    }
}

esp_err_t mqtt_publisher_subscribe(const char *topic, int qos, mqtt_message_cb_t cb)
{
    if (topic == NULL || cb == NULL) return ESP_ERR_INVALID_ARG;
    if (s_sub_count >= MQTT_MAX_SUBSCRIPTIONS) return ESP_ERR_NO_MEM;

    s_subs[s_sub_count] = (mqtt_sub_t){ .topic = topic, .qos = qos, .cb = cb };
    s_sub_count++;                                   // só publica o item depois de preenchido
    if (s_connected) subscribe_one(&s_subs[s_sub_count - 1]);   // registrado com o broker já conectado
    return ESP_OK;
}

esp_err_t mqtt_publisher_start(void)
{
    if (strcmp(MQTT_BROKER_HOST, "IP_DO_SERVIDOR") == 0 || strcmp(MQTT_PASSWORD, "SENHA_DO_ENV") == 0) {
        ESP_LOGE(TAG, "MQTT não configurado! Edite MQTT_BROKER_HOST e MQTT_PASSWORD em main/app_config.h");
        return ESP_ERR_INVALID_STATE;
    }

    esp_mqtt_client_config_t cfg = {
        .broker.address.hostname  = MQTT_BROKER_HOST,
        .broker.address.port      = MQTT_BROKER_PORT,
        .broker.address.transport = MQTT_TRANSPORT_OVER_TCP,
        .credentials.username     = MQTT_USERNAME,
        .credentials.client_id    = MQTT_CLIENT_ID,
        .credentials.authentication.password = MQTT_PASSWORD,
        .session.keepalive        = MQTT_KEEPALIVE_S,
        .session.disable_clean_session = (MQTT_PERSISTENT_SESSION != 0),
        .network.reconnect_timeout_ms = MQTT_RECONNECT_TIMEOUT_MS,
    };

    s_client = esp_mqtt_client_init(&cfg);
    if (s_client == NULL) return ESP_FAIL;

    ESP_ERROR_CHECK(esp_mqtt_client_register_event(s_client, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL));
    esp_err_t err = esp_mqtt_client_start(s_client);
    if (err == ESP_OK) LOGC_I(LOGC_CYAN, TAG, "Cliente MQTT iniciado -> %s:%d (user=%s)",
                                MQTT_BROKER_HOST, MQTT_BROKER_PORT, MQTT_USERNAME);
    return err;
}

bool mqtt_publisher_is_connected(void)
{
    return s_client != NULL && s_connected;
}

mqtt_pub_result_t mqtt_publisher_publish_sensor(const SensorReading_t *r, char *json_out)
{
    char local[MQTT_JSON_BUF_SIZE];
    char *buf = json_out ? json_out : local;

    if (s_client == NULL)  return MQTT_PUB_ERR_NOT_STARTED;
    if (!s_connected)      return MQTT_PUB_ERR_NOT_CONNECTED;
    if (r->ts_ms == 0)     return MQTT_PUB_ERR_NO_TIME;   // guia: sem NTP os dados cairiam em 1970

    // lumi = luminosidade em % (double, 0..100), convertida do ADC do LDR em ldr_adc_to_pct()
    int len = sensor_json_build(buf, MQTT_JSON_BUF_SIZE, r->board_id, r->temperature_c,
                                r->humidity_pct, r->lumi_pct, r->ts_ms);
    if (len < 0) return MQTT_PUB_ERR_FORMAT;

    // enqueue = não bloqueante (a task do Core 1 nunca trava esperando a rede)
    int id = esp_mqtt_client_enqueue(s_client, MQTT_TOPIC_SENSORES, buf, len,
                                     MQTT_QOS_SENSORES, MQTT_RETAIN_SENSORES, true);
    return (id >= 0) ? MQTT_PUB_OK : MQTT_PUB_ERR_ENQUEUE;
}

mqtt_pub_result_t mqtt_publisher_publish_setpoint(int setpoint_c, uint64_t ts_ms, char *json_out)
{
    char local[MQTT_JSON_BUF_SIZE];
    char *buf = json_out ? json_out : local;

    if (s_client == NULL)  return MQTT_PUB_ERR_NOT_STARTED;
    if (!s_connected)      return MQTT_PUB_ERR_NOT_CONNECTED;
    if (ts_ms == 0)        return MQTT_PUB_ERR_NO_TIME;

    int len = setpoint_json_build(buf, MQTT_JSON_BUF_SIZE, setpoint_c, ts_ms);
    if (len < 0) return MQTT_PUB_ERR_FORMAT;

    int id = esp_mqtt_client_enqueue(s_client, MQTT_TOPIC_SETPOINT, buf, len,
                                     MQTT_QOS_SETPOINT, MQTT_RETAIN_SETPOINT, true);
    return (id >= 0) ? MQTT_PUB_OK : MQTT_PUB_ERR_ENQUEUE;
}

const char *mqtt_pub_result_str(mqtt_pub_result_t res)
{
    switch (res) {
    case MQTT_PUB_OK:               return "ok";
    case MQTT_PUB_ERR_NOT_STARTED:  return "MQTT ainda nao iniciado";
    case MQTT_PUB_ERR_NOT_CONNECTED:return "sem conexao com o broker";
    case MQTT_PUB_ERR_NO_TIME:      return "NTP ainda nao sincronizou";
    case MQTT_PUB_ERR_FORMAT:       return "falha ao montar JSON";
    case MQTT_PUB_ERR_ENQUEUE:      return "broker/cliente recusou a mensagem";
    }
    return "?";
}
