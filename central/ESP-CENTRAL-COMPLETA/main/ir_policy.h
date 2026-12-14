#pragma once
/* Política IR: lógica pura, sem IDF (testável no PC).
 *
 * Todo quadro é o estado completo (liga o ar, COOL, TEMP, ventilador MAX); o ar nunca é desligado.
 * Envio orientado a evento, sem reenvio periódico. Parâmetros em control_params.h.
 *
 * Com Fuzzy válido:
 *   - BOOT: estado do Split desconhecido -> envia o setpoint calculado.
 *   - Só envia se o setpoint inteiro calculado != aplicado e |L_final - L_aplicado| >= histerese.
 *   - Intervalo mínimo entre quadros (IR_MIN_INTERVAL_S; IR_TURMA_MIN_INTERVAL_S se ΔL_ff >= IR_TURMA_DL_FF).
 *   - Passo máximo de 1 °C por comando (a menos que IR_TURMA_RELAX_STEP na entrada de turma).
 *   - Salto direto: se |alvo - aplicado| > IR_JUMP_DIRECT_C, envia o alvo de uma vez.
 *     Ex.: 20 -> 26 = 1 quadro de 26 °C; 20 -> 22 = passos de 1 °C. Histerese e intervalo valem antes do salto.
 *
 * Sem Fuzzy válido (DEGRADADO):
 *   - Envia CTRL_SETPOINT_SAFE_C de uma vez, sem histerese, intervalo nem passo. Se já é o aplicado, não reenvia.
 *   - Na volta do Fuzzy, o primeiro quadro ignora o intervalo mínimo (histerese e passo continuam valendo).
 *
 * L_aplicado = L_final do instante do envio. Se o passo foi limitado (não chegou ao alvo), ou se o quadro foi o
 * setpoint seguro, L_aplicado = L equivalente ao setpoint enviado; senão a histerese travaria os passos seguintes.
 */
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    IR_WHY_IDLE = 0,    // setpoint calculado == aplicado: nada a fazer
    IR_WHY_NO_FUZZY,    // sem Fuzzy válido e o setpoint seguro já está aplicado
    IR_WHY_HYST,        // setpoint mudou, mas dentro da histerese
    IR_WHY_GUARD,       // aguardando o intervalo mínimo entre quadros
    IR_WHY_BOOT,        // ENVIO: primeiro quadro após o boot
    IR_WHY_CHANGE,      // ENVIO: mudança de setpoint
    IR_WHY_TURMA,       // ENVIO: mudança por entrada de turma (guarda reduzida)
    IR_WHY_JUMP,        // ENVIO: salto direto ao alvo (diferença > IR_JUMP_DIRECT_C)
    IR_WHY_DEGRADED,    // ENVIO: Fuzzy inválido, setpoint seguro
} ir_why_t;

typedef struct {
    bool     known;          // false no boot (estado do Split desconhecido)
    bool     fallback;       // true se o último quadro foi o setpoint seguro do modo DEGRADADO
    int      applied_c;      // setpoint aplicado [°C]
    float    l_applied;      // L de referência do aplicado (histerese) [pontos]
    uint64_t last_send_ms;   // uptime (ms) do último quadro
} ir_policy_t;

typedef struct {
    bool     send;           // true = enviar `temp_c` agora
    int      temp_c;         // temperatura a enviar (já com o passo limitado)
    int      target_c;       // setpoint calculado pela malha (alvo)
    ir_why_t why;
    uint32_t wait_s;         // se why == IR_WHY_GUARD: segundos que faltam
} ir_decision_t;

void ir_policy_init(ir_policy_t *p);

/* Decide o que fazer neste ciclo. Não altera o estado. now_ms = uptime monotônico (ms). */
ir_decision_t ir_policy_decide(const ir_policy_t *p, uint64_t now_ms, bool fuzzy_valid,
                               float l_final, float dl_ff, int target_c);

/* Registra um envio bem-sucedido (chamar só se o quadro foi aceito pelo driver). */
void ir_policy_commit(ir_policy_t *p, const ir_decision_t *d, uint64_t now_ms, float l_final);

const char *ir_why_str(ir_why_t why);
