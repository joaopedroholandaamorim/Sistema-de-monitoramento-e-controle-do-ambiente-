#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "ir_service.h"
#include "ir_sender.h"
#include "app_config.h"
#include "control_params.h"

static const char *TAG = "IR";

bool ir_sender_start(void)
{
    if (!ir_service_start(IR_GPIO, IR_CORE)) {
        ESP_LOGE(TAG, "Driver IR nao iniciou (GPIO %d, core %d)", IR_GPIO, IR_CORE);
        return false;
    }
    ESP_LOGI(TAG, "Driver IR pronto (GPIO %d, core %d; %dx por setpoint)", IR_GPIO, IR_CORE, IR_SEND_COUNT);
    return true;
}

bool ir_sender_send_setpoint(int temp_c)
{
    if (temp_c < 0 || temp_c > 255 || !ir_service_ready()) return false;

    // O quadro é emitido IR_SEND_COUNT vezes pela mesma saída (GPIO), com IR_SEND_GAP_MS entre elas
    // (mais confiável: se uma emissão se perder, a seguinte repete o estado completo).
    for (int i = 0; i < IR_SEND_COUNT; i++) {
        if (i > 0) vTaskDelay(pdMS_TO_TICKS(IR_SEND_GAP_MS));
        bool ok = ir_request_temperature((uint8_t)temp_c);
        if (i == 0 && !ok) return false;                        // nada saiu: a política tenta de novo no próximo ciclo
        if (!ok) ESP_LOGW(TAG, "Emissao %d/%d de %d C recusada pelo driver (fila cheia?)", i + 1, IR_SEND_COUNT, temp_c);
    }
    return true;
}
