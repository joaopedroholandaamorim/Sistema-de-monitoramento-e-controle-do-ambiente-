#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "log_colors.h"
#include "cJSON.h"
#include "occupancy_receiver.h"
#include "control_task.h"
#include "occupancy_filter.h"
#include "mqtt_publisher.h"
#include "time_sync.h"
#include "control_params.h"
#include "app_config.h"

static const char *TAG = "OCC";

#define MIN_VALID_TS_MS     1700000000000ULL   // < nov/2023 => provavelmente enviado em SEGUNDOS
#define MAX_COUNT_VALUE     1000000.0          // sanidade p/ entradas/saidas
#define WARN_MIN_INTERVAL_MS 10000             // limita avisos de descarte no terminal

/* ---- Estado compartilhado (protegido por s_mutex) ---- */
static SemaphoreHandle_t s_mutex;
static occ_filter_t      s_filter;
static int32_t           s_people;             // <<< people = entradas - saidas
static uint64_t          s_ts_ms;              // ts_ms da última amostra aceita
static bool              s_has_data;

/* ---- Controle de log (só usado na task MQTT) ---- */
static bool      s_printed;
static int32_t   s_last_printed_people;
static uint32_t  s_rejected;
static TickType_t s_last_warn;

static void reject(const char *reason)
{
    s_rejected++;
    TickType_t now = xTaskGetTickCount();
    if (s_last_warn == 0 || (now - s_last_warn) >= pdMS_TO_TICKS(WARN_MIN_INTERVAL_MS)) {
        s_last_warn = now;
        ESP_LOGW(TAG, "Contagem descartada: %s (total descartadas=%lu)", reason, (unsigned long)s_rejected);
    }
}

/* Lê um campo numérico inteiro >= 0 do JSON. */
static bool get_uint_field(const cJSON *root, const char *name, double max, uint64_t *out)
{
    const cJSON *it = cJSON_GetObjectItemCaseSensitive((cJSON *)root, name);
    if (!cJSON_IsNumber(it)) return false;
    double v = it->valuedouble;
    if (v < 0 || v > max || v != floor(v)) return false;
    *out = (uint64_t)v;
    return true;
}

/* Callback do MQTT (task do cliente MQTT, Core 1)
 * Payload: {"entradas":3,"saidas":1,"ts_ms":1795887871406,"lifetime":320}
 * Só entradas, saidas e ts_ms são lidos (busca por nome). O "lifetime" do bridge (segundos)
 * NÃO é usado: nem lido nem validado; a validade da amostra vem do ts_ms (OCC_VALID_MS). */
static void on_occupancy_msg(const char *topic, const char *payload, int len)
{
    cJSON *root = cJSON_ParseWithLength(payload, (size_t)len);
    if (root == NULL) { reject("JSON invalido"); return; }

    uint64_t entradas, saidas, ts_ms;
    bool ok = get_uint_field(root, "entradas", MAX_COUNT_VALUE, &entradas) &&
              get_uint_field(root, "saidas",   MAX_COUNT_VALUE, &saidas)   &&
              get_uint_field(root, "ts_ms",    9e15,            &ts_ms);
    cJSON_Delete(root);
    if (!ok)                    { reject("campos entradas/saidas/ts_ms ausentes ou invalidos"); return; }
    if (ts_ms < MIN_VALID_TS_MS){ reject("ts_ms invalido (enviado em segundos?)"); return; }

    // Validade pelo ts_ms: amostra velha demais (ex.: atraso de rede/relogio) não entra no filtro
    uint64_t now = time_sync_unix_ms();
    if (now != 0 && now > ts_ms && (now - ts_ms) > OCC_VALID_MS) { reject("amostra velha (ts_ms fora da validade)"); return; }

    // people = entradas - saidas. Resultado negativo é arredondado para ZERO (não existe
    // contagem negativa de pessoas).
    int32_t people = (int32_t)entradas - (int32_t)saidas;
    if (people < 0) people = 0;

    xSemaphoreTake(s_mutex, portMAX_DELAY);
    bool accepted = occ_filter_push(&s_filter, people, ts_ms);   // mediana -> N_med (N_lag: ver occupancy_lag_step)
    float n_med = s_filter.n_med, n_lag = s_filter.n_lag;
    if (accepted) { s_people = people; s_ts_ms = ts_ms; s_has_data = true; }
    xSemaphoreGive(s_mutex);

    if (accepted) control_task_notify();   // acorda a malha na hora (feed-forward reage sem esperar o tick)
    if (!accepted) return;      // ts_ms repetido/antigo: ignorado em silêncio (não suja o terminal)

    // Terminal: só imprime quando people MUDA (ou na 1ª amostra)
    if (!s_printed || people != s_last_printed_people) {
        s_printed = true;
        s_last_printed_people = people;
        LOGC_I(LOGC_CYAN, TAG, "E=%llu S=%llu -> people=%ld | N_med=%.1f | N_lag=%.2f | ts_ms=%llu",
                 (unsigned long long)entradas, (unsigned long long)saidas, (long)people,
                 (double)n_med, (double)n_lag, (unsigned long long)ts_ms);
    }
}

esp_err_t occupancy_receiver_init(void)
{
    s_mutex = xSemaphoreCreateMutex();
    if (s_mutex == NULL) return ESP_ERR_NO_MEM;

    occ_filter_init(&s_filter, OCC_MEDIAN_WINDOW, OCC_TAU_N_S);
    return mqtt_publisher_subscribe(MQTT_TOPIC_OCCUPANCY, MQTT_QOS_OCCUPANCY, on_occupancy_msg);
}

void occupancy_lag_step(float dt_s)
{
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    occ_filter_step(&s_filter, dt_s);
    xSemaphoreGive(s_mutex);
}

bool occupancy_get_snapshot(occupancy_snapshot_t *out)
{
    uint64_t now = time_sync_unix_ms();

    xSemaphoreTake(s_mutex, portMAX_DELAY);
    out->people = s_people;
    out->n_med  = s_filter.n_med;
    out->n_lag  = s_filter.n_lag;
    out->ts_ms  = s_ts_ms;
    bool has    = s_has_data;
    xSemaphoreGive(s_mutex);

    uint64_t age = (now > out->ts_ms) ? (now - out->ts_ms) : 0;
    out->age_ms  = (age > UINT32_MAX) ? UINT32_MAX : (uint32_t)age;
    out->valid   = has && now != 0 && out->age_ms <= OCC_VALID_MS;
    return out->valid;
}
