#pragma once
/* Cores do terminal (códigos ANSI embutidos na própria mensagem; funcionam com o idf.py monitor,
 * o terminal do VS Code/ESP-IDF e PuTTY. Não dependem de CONFIG_LOG_COLORS).
 *
 * Padrão da central:
 *   VERMELHO  erro               (ESP_LOGE)
 *   AMARELO   aviso              (ESP_LOGW)
 *   VERDE     demais sucessos    (ESP_LOGI: boot, Wi-Fi, NTP...)
 *   MAGENTA   sucesso do rádio nRF24 (leitura recebida, status do chip)
 *   CIANO     sucesso do MQTT    (conexão, assinatura, envio, recepção)
 *   BRANCO    cálculos da malha  (controle, decisões da política IR)
 *   AZUL      envio do IR        (quadro emitido pelo LED IR)
 *
 * Para trocar uma cor, altere só os códigos abaixo. */
#include <inttypes.h>
#include "esp_log.h"

#define LOGC_RESET    "\033[0m"
#define LOGC_MAGENTA  "\033[0;35m"
#define LOGC_CYAN     "\033[0;36m"
#define LOGC_WHITE    "\033[1;37m"
#define LOGC_BLUE     "\033[0;94m"   /* azul claro (legível em fundo preto); azul escuro: "\033[0;34m" */

/* Igual ao ESP_LOGI (mesmo formato "I (tempo) TAG: msg" e mesmo filtro de nível), só que colorido. */
#define LOGC_I(color, tag, fmt, ...)                                                              \
    do {                                                                                          \
        if (esp_log_level_get(tag) >= ESP_LOG_INFO) {                                             \
            esp_log_write(ESP_LOG_INFO, tag, color "I (%" PRIu32 ") %s: " fmt LOGC_RESET "\n",    \
                          esp_log_timestamp(), tag, ##__VA_ARGS__);                               \
        }                                                                                         \
    } while (0)
