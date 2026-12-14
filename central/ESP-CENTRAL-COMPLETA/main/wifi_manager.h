#pragma once
/* Wi-Fi em modo estação (STA) com reconexão automática. */
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

/* Inicializa netif/event loop/Wi-Fi e começa a conectar (não bloqueia).
 * Credenciais vêm de app_config.h. */
esp_err_t wifi_manager_start(void);

/* Bloqueia até obter IP ou estourar o timeout. Retorna true se conectado. */
bool wifi_manager_wait_connected(uint32_t timeout_ms);

/* true se há IP atribuído neste instante. */
bool wifi_manager_is_connected(void);
