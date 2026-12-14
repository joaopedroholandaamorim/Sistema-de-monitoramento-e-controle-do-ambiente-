#pragma once
/* Recepção do resultado do Fuzzy (Core 1).
 *
 *   MQTT /server/level  {"ts_ms":1731590400123,"level":40.33}
 *        -> valida -> guarda L_fuzzy (centroide) com o seu ts_ms
 *
 * A fonte da verdade do tempo é o ts_ms do payload (ordem e validade). */
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

typedef struct {
    float    level;     // L_fuzzy: centroide recebido [pontos]
    uint64_t ts_ms;     // ts_ms da última amostra aceita (Unix ms)
    uint32_t age_ms;    // idade da amostra agora (relógio NTP - ts_ms)
    bool     valid;     // há amostra, NTP ok e age_ms <= FUZZY_VALID_MS
} fuzzy_snapshot_t;

/* Registra a assinatura no módulo MQTT. Chamar ANTES de mqtt_publisher_start(). */
esp_err_t fuzzy_receiver_init(void);

/* Preenche `out` com o estado atual. Retorna out->valid. Thread-safe. */
bool fuzzy_get_snapshot(fuzzy_snapshot_t *out);
