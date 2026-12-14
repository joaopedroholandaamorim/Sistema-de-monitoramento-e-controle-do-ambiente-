#pragma once
/* Task de controle (Core 1, orientada a evento + tick de segurança CTRL_PERIOD_S).
 * Passos implementados: 1) coleta, 2) feed-forward, 3) combinação com o Fuzzy, 4) setpoint,
 * 5) política IR / envio (ir_policy.c + ir_sender.c), 6) publicação no banco do setpoint ACIONADO pelo IR
 * (wsn/central/setpoint_central: ao acionar o IR, a cada Fuzzy novo e a cada DB_PUBLISH_PERIOD_S). */
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

typedef enum {
    CTRL_MODE_FULL = 0,   // Fuzzy válido + ocupação válida: L_final = L_fuzzy + ΔL_ff
    CTRL_MODE_NO_OCC,     // Fuzzy válido, ocupação inválida: ΔL_ff = 0
    CTRL_MODE_DEGRADED,   // Fuzzy inválido: setpoint seguro (CTRL_SETPOINT_SAFE_C)
} ctrl_mode_t;

/* Variáveis calculadas a cada ciclo (reservadas para os próximos passos: IR e telemetria). */
typedef struct {
    ctrl_mode_t mode;
    bool    fuzzy_valid, occ_valid;
    uint32_t fuzzy_age_ms; // idade do último Fuzzy (agora NTP - ts_ms do Fuzzy) [ms]; vence em FUZZY_VALID_MS
    float   l_fuzzy;      // centroide recebido                      [pontos] (só com Fuzzy válido)
    int32_t people;       // entradas - saidas
    float   n_med, n_lag; // mediana e filtro passa-baixas da ocupação
    float   dl_ff;        // ΔL_ff                                    [pontos]
    float   l_final;      // L_final                                  [pontos] (só com Fuzzy válido)
    int     setpoint_c;   // setpoint calculado                       [°C]
    int     ir_applied_c; // setpoint aplicado ao Split (0 = ainda desconhecido, nenhum quadro enviado)
    float   ir_l_applied; // L de referência do aplicado (histerese) [pontos]
} control_state_t;

/* Avisa a task que chegou dado novo (Fuzzy ou contagem). Pode ser chamada de qualquer task (não de ISR),
 * antes ou depois de control_task_start(); não bloqueia. A task acorda na hora em vez de esperar o tick. */
void control_task_notify(void);

/* Cria a task (Core 1). Chamar DEPOIS de occupancy_receiver_init() e fuzzy_receiver_init(). */
esp_err_t control_task_start(void);

/* Cópia consistente do último estado calculado. Retorna false se ainda não houve ciclo. */
bool control_get_state(control_state_t *out);
