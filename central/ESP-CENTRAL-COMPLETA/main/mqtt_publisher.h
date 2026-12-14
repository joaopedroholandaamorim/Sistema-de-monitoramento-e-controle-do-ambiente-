#pragma once
/* Cliente MQTT (Core 1): conecta no Mosquitto, publica as leituras dos sensores
 * (wsn/central/sensores -> Telegraf -> InfluxDB) e entrega mensagens recebidas aos módulos
 * que assinaram tópicos (ex.: occupancy_receiver). Parâmetros em app_config.h. */
#include <stdbool.h>
#include "esp_err.h"
#include "sensor_types.h"

typedef enum {
    MQTT_PUB_OK = 0,
    MQTT_PUB_ERR_NOT_STARTED,    // cliente MQTT ainda não foi iniciado
    MQTT_PUB_ERR_NOT_CONNECTED,  // sem conexão com o broker (leitura descartada)
    MQTT_PUB_ERR_NO_TIME,        // NTP ainda não sincronizou (ts_ms seria inválido)
    MQTT_PUB_ERR_FORMAT,         // falha ao montar o JSON (valor inválido)
    MQTT_PUB_ERR_ENQUEUE,        // cliente MQTT recusou a mensagem
} mqtt_pub_result_t;

/* Callback de mensagem recebida. Roda na task do cliente MQTT (Core 1): mantenha curto e
 * NÃO bloqueie. `payload` chega terminado em '\0'; `len` não conta o terminador. */
typedef void (*mqtt_message_cb_t)(const char *topic, const char *payload, int len);

/* Registra uma assinatura (tópico exato, sem curingas). Pode ser chamada antes ou depois de
 * mqtt_publisher_start(); a assinatura é refeita a cada (re)conexão com o broker. */
esp_err_t mqtt_publisher_subscribe(const char *topic, int qos, mqtt_message_cb_t cb);

/* Cria e inicia o cliente MQTT (chamar com Wi-Fi já conectado). */
esp_err_t mqtt_publisher_start(void);

/* true se há sessão ativa com o broker. */
bool mqtt_publisher_is_connected(void);

/* Publica uma leitura (não bloqueante). Se json_out != NULL, recebe o JSON enviado
 * (buffer com pelo menos MQTT_JSON_BUF_SIZE bytes) para fins de log. */
#define MQTT_JSON_BUF_SIZE 128
mqtt_pub_result_t mqtt_publisher_publish_sensor(const SensorReading_t *r, char *json_out);

/* Publica o setpoint APLICADO pelo IR (wsn/central/setpoint_central, não bloqueante).
 * Chamado pela control_task quando o IR aciona um quadro, a cada Fuzzy novo e a cada DB_PUBLISH_PERIOD_S. ts_ms = Unix ms (NTP). Se json_out != NULL, recebe o JSON enviado
 * (mínimo MQTT_JSON_BUF_SIZE bytes). */
mqtt_pub_result_t mqtt_publisher_publish_setpoint(int setpoint_c, uint64_t ts_ms, char *json_out);

const char *mqtt_pub_result_str(mqtt_pub_result_t res);
