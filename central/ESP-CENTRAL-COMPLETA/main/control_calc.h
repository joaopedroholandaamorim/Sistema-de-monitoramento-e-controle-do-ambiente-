#pragma once
/* Cálculos da malha de controle (funções puras, sem IDF -> testáveis no PC).
 * Constantes em control_params.h. */

/* limitar(v, lo, hi) */
float ctrl_limit(float v, float lo, float hi);

/* ΔL_ff = limitar(K_occ·(N_med − N_lag), −CTRL_DL_FF_LIMIT, +CTRL_DL_FF_LIMIT) [pontos] */
float ctrl_calc_dl_ff(float n_med, float n_lag);

/* L_final = limitar(L_fuzzy + ΔL_ff, CTRL_L_MIN, CTRL_L_MAX) [pontos] */
float ctrl_calc_l_final(float l_fuzzy, float dl_ff);

/* setpoint = arredondar(T_max − L_final/100 · (T_max − T_min)) [°C] */
int ctrl_calc_setpoint(float l_final);

/* Inversa do setpoint: L equivalente (centro da faixa) de um setpoint inteiro [pontos].
 * L = (T_max − setpoint)/(T_max − T_min)·100. Usada pela política IR (ir_policy.c). */
float ctrl_l_from_setpoint(int setpoint_c);
