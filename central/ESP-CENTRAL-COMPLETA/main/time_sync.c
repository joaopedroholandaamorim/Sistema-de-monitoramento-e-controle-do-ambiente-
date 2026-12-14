#include <sys/time.h>
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "time_sync.h"
#include "app_config.h"

static const char *TAG = "NTP";

// Qualquer data anterior a nov/2023 significa "relógio ainda em 1970" (não sincronizado).
#define MIN_VALID_UNIX_S  1700000000LL

esp_err_t time_sync_start(void)
{
    esp_sntp_config_t cfg = ESP_NETIF_SNTP_DEFAULT_CONFIG(NTP_SERVER);
    esp_err_t err = esp_netif_sntp_init(&cfg);
    if (err == ESP_OK) ESP_LOGI(TAG, "SNTP iniciado (servidor: %s)", NTP_SERVER);
    else               ESP_LOGE(TAG, "Falha ao iniciar SNTP: %s", esp_err_to_name(err));
    return err;
}

bool time_sync_wait(uint32_t timeout_ms)
{
    return esp_netif_sntp_sync_wait(pdMS_TO_TICKS(timeout_ms)) == ESP_OK;
}

uint64_t time_sync_unix_ms(void)
{
    struct timeval tv;
    if (gettimeofday(&tv, NULL) != 0 || tv.tv_sec < MIN_VALID_UNIX_S) return 0;
    return (uint64_t)tv.tv_sec * 1000ULL + (uint64_t)(tv.tv_usec / 1000);
}
