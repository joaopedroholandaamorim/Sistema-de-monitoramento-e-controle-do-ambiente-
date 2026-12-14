#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "cJSON.h"
#include "fuzzy_receiver.h"
#include "control_task.h"
#include "mqtt_publisher.h"
#include "time_sync.h"
#include "control_params.h"
#include "app_config.h"

static const char *TAG = "FUZZY";

#define MIN_VALID_TS_MS       1700000000000ULL   // < nov/2023 => provavelmente enviado em SEGUNDOS
#define WARN_MIN_INTERVAL_MS  10000              // limita avisos de descarte no terminal

/* ---- Estado compartilhado (protegido por s_mutex) ---- */
static SemaphoreHandle_t s_mutex;
static float     s_level;                        // <<< L_fuzzy (centroide)
static uint64_t  s_ts_ms;
static bool      s_has_data;

/* ---- Controle de log (só usado na task MQTT) ---- */
static uint32_t   s_rejected;
static TickType_t s_last_warn;

static void reject(const char *reason)
{
    s_rejected++;
    TickType_t now = xTaskGetTickCount();
    if (s_last_warn == 0 || (now - s_last_warn) >= pdMS_TO_TICKS(WARN_MIN_INTERVAL_MS)) {
        s_last_warn = now;
        ESP_LOGW(TAG, "Resultado descartado: %s (total descartados=%lu)", reason, (unsigned long)s_rejected);
    }
}

/* Callback do MQTT (task do cliente MQTT, Core 1) */
static void on_fuzzy_msg(const char *topic, const char *payload, int len)
{
    cJSON *root = cJSON_ParseWithLength(payload, (size_t)len);
    if (root == NULL) { reject("JSON invalido"); return; }

    const cJSON *j_ts    = cJSON_GetObjectItemCaseSensitive(root, "ts_ms");
    const cJSON *j_level = cJSON_GetObjectItemCaseSensitive(root, "level");
    bool ok = cJSON_IsNumber(j_ts) && cJSON_IsNumber(j_level);
    double ts_d    = ok ? j_ts->valuedouble    : 0;
    double level_d = ok ? j_level->valuedouble : 0;
    cJSON_Delete(root);

    if (!ok)                                   { reject("campos ts_ms/level ausentes ou nao numericos"); return; }
    if (ts_d < (double)MIN_VALID_TS_MS || ts_d > 9e15) { reject("ts_ms invalido (enviado em segundos?)"); return; }
    if (!isfinite(level_d) || level_d < FUZZY_LEVEL_MIN || level_d > FUZZY_LEVEL_MAX) {
        reject("level fora da faixa [FUZZY_LEVEL_MIN, FUZZY_LEVEL_MAX]"); return;
    }
    uint64_t ts_ms = (uint64_t)ts_d;

    // Validade pelo ts_ms: amostra velha demais não entra
    uint64_t now = time_sync_unix_ms();
    if (now != 0 && now > ts_ms && (now - ts_ms) > FUZZY_VALID_MS) { reject("amostra velha (ts_ms fora da validade)"); return; }

    bool fresh = false;
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    if (!s_has_data || ts_ms > s_ts_ms) {      // ts_ms manda: repetido/antigo é ignorado em silêncio
        s_level = (float)level_d;
        s_ts_ms = ts_ms;
        s_has_data = true;
        fresh = true;
    }
    xSemaphoreGive(s_mutex);

    if (fresh) control_task_notify();          // acorda a malha na hora (não espera o tick)
}

esp_err_t fuzzy_receiver_init(void)
{
    s_mutex = xSemaphoreCreateMutex();
    if (s_mutex == NULL) return ESP_ERR_NO_MEM;
    return mqtt_publisher_subscribe(MQTT_TOPIC_FUZZY_LEVEL, MQTT_QOS_FUZZY_LEVEL, on_fuzzy_msg);
}

bool fuzzy_get_snapshot(fuzzy_snapshot_t *out)
{
    uint64_t now = time_sync_unix_ms();

    xSemaphoreTake(s_mutex, portMAX_DELAY);
    out->level = s_level;
    out->ts_ms = s_ts_ms;
    bool has   = s_has_data;
    xSemaphoreGive(s_mutex);

    uint64_t age = (now > out->ts_ms) ? (now - out->ts_ms) : 0;
    out->age_ms  = (age > UINT32_MAX) ? UINT32_MAX : (uint32_t)age;
    out->valid   = has && now != 0 && out->age_ms <= FUZZY_VALID_MS;
    return out->valid;
}
