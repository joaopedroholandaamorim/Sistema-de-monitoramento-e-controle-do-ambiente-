#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "ir_policy.h"
#include "control_calc.h"
#include "control_params.h"

void ir_policy_init(ir_policy_t *p)
{
    memset(p, 0, sizeof(*p));
}

ir_decision_t ir_policy_decide(const ir_policy_t *p, uint64_t now_ms, bool fuzzy_valid,
                               float l_final, float dl_ff, int target_c)
{
    ir_decision_t d = { .send = false, .temp_c = 0, .target_c = target_c, .why = IR_WHY_IDLE, .wait_s = 0 };

    // Sem Fuzzy válido: vai direto ao setpoint seguro, sem histerese, intervalo nem passo
    if (!fuzzy_valid) {
        d.target_c = CTRL_SETPOINT_SAFE_C;
        if (p->known && p->applied_c == CTRL_SETPOINT_SAFE_C) { d.why = IR_WHY_NO_FUZZY; return d; }
        d.send   = true;
        d.temp_c = CTRL_SETPOINT_SAFE_C;
        d.why    = IR_WHY_DEGRADED;
        return d;
    }

    if (!p->known) { d.send = true; d.temp_c = target_c; d.why = IR_WHY_BOOT; return d; }

    if (target_c == p->applied_c) { d.why = IR_WHY_IDLE; return d; }

    // Histerese em L: evita enviar por oscilações perto da fronteira de arredondamento
    if (fabsf(l_final - p->l_applied) < IR_HYST_POINTS) { d.why = IR_WHY_HYST; return d; }

    // Intervalo mínimo entre quadros (menor na entrada de turma). Ignorado no 1º quadro após o setpoint seguro
    bool turma = dl_ff >= IR_TURMA_DL_FF;
    uint64_t min_ms  = (uint64_t)(turma ? IR_TURMA_MIN_INTERVAL_S : IR_MIN_INTERVAL_S) * 1000ULL;
    uint64_t elapsed = now_ms - p->last_send_ms;
    if (!p->fallback && elapsed < min_ms) {
        d.why = IR_WHY_GUARD;
        d.wait_s = (uint32_t)((min_ms - elapsed + 999) / 1000);
        return d;
    }

    // Passo máximo por comando, exceto no salto direto
    int step = target_c - p->applied_c;
    bool jump = abs(step) > IR_JUMP_DIRECT_C;
    if (!jump && !(turma && IR_TURMA_RELAX_STEP)) {
        if (step >  IR_MAX_STEP_C) step =  IR_MAX_STEP_C;
        if (step < -IR_MAX_STEP_C) step = -IR_MAX_STEP_C;
    }
    d.send   = true;
    d.temp_c = p->applied_c + step;
    d.why    = jump ? IR_WHY_JUMP : (turma ? IR_WHY_TURMA : IR_WHY_CHANGE);
    return d;
}

void ir_policy_commit(ir_policy_t *p, const ir_decision_t *d, uint64_t now_ms, float l_final)
{
    bool safe = (d->why == IR_WHY_DEGRADED);   // l_final é NAN neste caso
    p->known        = true;
    p->fallback     = safe;
    p->applied_c    = d->temp_c;
    p->last_send_ms = now_ms;
    p->l_applied    = (!safe && d->temp_c == d->target_c) ? l_final : ctrl_l_from_setpoint(d->temp_c);
}

const char *ir_why_str(ir_why_t why)
{
    switch (why) {
    case IR_WHY_IDLE:     return "estavel";
    case IR_WHY_NO_FUZZY: return "sem Fuzzy valido";
    case IR_WHY_HYST:     return "dentro da histerese";
    case IR_WHY_GUARD:    return "aguardando intervalo minimo";
    case IR_WHY_BOOT:     return "boot (1o Fuzzy valido)";
    case IR_WHY_CHANGE:   return "mudanca de setpoint";
    case IR_WHY_TURMA:    return "entrada de turma";
    case IR_WHY_JUMP:     return "salto direto (diferenca grande)";
    case IR_WHY_DEGRADED: return "modo degradado (setpoint seguro)";
    }
    return "?";
}
