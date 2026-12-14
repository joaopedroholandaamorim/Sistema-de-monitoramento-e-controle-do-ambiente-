#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "network_task.h"
#include "wifi_manager.h"
#include "time_sync.h"
#include "mqtt_publisher.h"
#include "occupancy_receiver.h"
#include "fuzzy_receiver.h"
#include "control_task.h"
#include "app_config.h"

static const char *TAG = "CORE1_NET";

void network_task(void *pvParameters)
{
    ESP_LOGI(TAG, "network_task rodando no Core %d", (int)xPortGetCoreID());

    // NVS é exigido pelo driver Wi-Fi (calibração do rádio)
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    // Assinaturas MQTT (registradas antes do MQTT subir; refeitas a cada reconexão)
    if (occupancy_receiver_init() != ESP_OK) {
        ESP_LOGE(TAG, "Falha ao registrar a assinatura de ocupação");
    }
    if (fuzzy_receiver_init() != ESP_OK) {
        ESP_LOGE(TAG, "Falha ao registrar a assinatura do Fuzzy");
    }

    // Task de controle (Core 1): precisa dos dois receptores já inicializados
    if (control_task_start() != ESP_OK) {
        ESP_LOGE(TAG, "Falha ao criar a task de controle");
    }

    // 1) Wi-Fi
    if (wifi_manager_start() != ESP_OK) {
        ESP_LOGE(TAG, "Rede não iniciada: corrija app_config.h. Leituras seguem só no terminal.");
        vTaskDelete(NULL);
        return;
    }
    while (!wifi_manager_wait_connected(10000)) {
        ESP_LOGW(TAG, "Aguardando Wi-Fi...");
    }

    // 2) NTP (necessário para o ts_ms em Unix ms)
    if (time_sync_start() == ESP_OK) {
        if (time_sync_wait(NTP_SYNC_WAIT_MS)) ESP_LOGI(TAG, "Relógio sincronizado via NTP");
        else ESP_LOGW(TAG, "NTP ainda não sincronizou; leituras só serão enviadas após sincronizar");
    }

    // 3) MQTT
    if (mqtt_publisher_start() != ESP_OK) {
        ESP_LOGE(TAG, "MQTT não iniciado: corrija app_config.h. Leituras seguem só no terminal.");
    }

    ESP_LOGI(TAG, "Inicialização de rede concluída");
    vTaskDelete(NULL);
}
