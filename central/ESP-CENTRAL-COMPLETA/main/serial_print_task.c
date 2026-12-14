#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "log_colors.h"
#include "sensor_types.h"
#include "mqtt_publisher.h"

static const char *TAG = "CORE1_PRINT";

#define WARN_MIN_INTERVAL_MS  5000   // limita o spam de avisos quando o envio falha

// Consumidor da fila (Core 1): imprime a leitura no terminal e a envia ao InfluxDB via MQTT.
void serial_print_task(void *pvParameters) {
    QueueHandle_t q = (QueueHandle_t)pvParameters;
    SensorReading_t r;
    char json[MQTT_JSON_BUF_SIZE];
    uint32_t enviados = 0, falhas = 0;
    TickType_t last_warn = 0;

    ESP_LOGI(TAG, "serial_print_task rodando no Core %d", (int)xPortGetCoreID());

    while (1) {
        // Bloqueia sem consumir CPU até chegar item
        if (xQueueReceive(q, &r, portMAX_DELAY) == pdTRUE) {
            // 1) Terminal (comportamento original)
            LOGC_I(LOGC_MAGENTA, TAG, "[Core %d] No %u | T=%.2f C | UR=%.2f %% | LDR=%u (%.1f %%) | t=%lu ms",
                     (int)xPortGetCoreID(), r.board_id, r.temperature_c,
                     r.humidity_pct, r.adc_raw, r.lumi_pct, (unsigned long)r.rx_uptime_ms);

            // 2) MQTT -> Telegraf -> InfluxDB (tópico wsn/central/sensores)
            mqtt_pub_result_t res = mqtt_publisher_publish_sensor(&r, json);
            if (res == MQTT_PUB_OK) {
                enviados++;
                LOGC_I(LOGC_CYAN, TAG, "[MQTT] #%lu enviado: %s", (unsigned long)enviados, json);
            } else {
                falhas++;
                if ((xTaskGetTickCount() - last_warn) >= pdMS_TO_TICKS(WARN_MIN_INTERVAL_MS) || last_warn == 0) {
                    last_warn = xTaskGetTickCount();
                    ESP_LOGW(TAG, "[MQTT] leitura NAO enviada: %s (falhas=%lu, enviados=%lu)",
                             mqtt_pub_result_str(res), (unsigned long)falhas, (unsigned long)enviados);
                }
            }
        }
    }
}
