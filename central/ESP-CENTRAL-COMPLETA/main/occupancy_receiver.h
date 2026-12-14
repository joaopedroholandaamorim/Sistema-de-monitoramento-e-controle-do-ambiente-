#pragma once
/* Recepção da contagem de pessoas (Core 1).
 *
 *   MQTT wsn/occupancy/contagem  {"entradas":3,"saidas":1,"ts_ms":1795887871406,"lifetime":320}
 *        -> valida -> people = max(0, entradas - saidas) -> mediana (N_med)
 *
 * Campos lidos: entradas, saidas, ts_ms. O campo "lifetime" (segundos, vindo do bridge) e
 * qualquer outro campo extra são IGNORADOS de propósito.
 *
 * N_lag NÃO depende da chegada de mensagens: a task de controle o avança a cada ciclo
 * chamando occupancy_lag_step(). A fonte da verdade do tempo é o ts_ms do payload
 * (ordem das amostras e validade). */
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

/* Estado pronto para a task de controle (cópia consistente, thread-safe). */
typedef struct {
    int32_t  people;    // entradas - saidas (>= 0)
    float    n_med;     // mediana das últimas amostras de people
    float    n_lag;     // N_med filtrado (passa-baixas, τ_n)
    uint64_t ts_ms;     // ts_ms da última amostra aceita (Unix ms)
    uint32_t age_ms;    // idade da amostra agora (relógio NTP - ts_ms)
    bool     valid;     // há amostra, NTP ok e age_ms <= OCC_VALID_MS
} occupancy_snapshot_t;

/* Inicializa o estado e registra a assinatura no módulo MQTT.
 * Chamar ANTES de mqtt_publisher_start() (ver network_task.c). */
esp_err_t occupancy_receiver_init(void);

/* Avança N_lag em dt_s segundos usando o último N_med. Chamar UMA vez por ciclo de controle
 * (dt_s = CTRL_PERIOD_S). Seguro de qualquer task. */
void occupancy_lag_step(float dt_s);

/* Preenche `out` com o estado atual. Retorna out->valid. Pode ser chamada de qualquer task. */
bool occupancy_get_snapshot(occupancy_snapshot_t *out);
