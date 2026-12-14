#pragma once
/* Constantes da malha de controle. [PROVISÓRIO] = calibrar em campo.
 *
 * Fórmulas (control_calc.c):
 *   ΔL_ff    = limitar( K_occ · (N_med − N_lag), −DL_FF_LIMIT, +DL_FF_LIMIT )
 *   L_final  = limitar( L_fuzzy + ΔL_ff, L_MIN, L_MAX )
 *   setpoint = arredondar( T_max − L_final/100 · (T_max − T_min) )
 */

/* ---------------------------------- CICLO -------------------------------------------- */
#define CTRL_PERIOD_S          10       /* tick de segurança da task de controle [s]; Fuzzy ou contagem nova acordam a task antes */
#define CTRL_EVENT_COALESCE_MS 200      /* espera após o aviso de dado novo para juntar Fuzzy + contagem quase simultâneos [ms] */

/* -------------------- FEED-FORWARD PELA OCUPAÇÃO (N_med, N_lag, ΔL_ff) --------------- */
#define CTRL_K_OCC             1.2f     /* [PROVISÓRIO] pontos de L por pessoa (calibrar c/ Grupo 2) */
#define OCC_TAU_N_S            900.0f   /* [PROVISÓRIO] τ_n: constante de tempo da sala [s]          */
#define CTRL_DL_FF_LIMIT       25.0f    /* [PROVISÓRIO] limite de |ΔL_ff| [pontos]                   */
#define OCC_MEDIAN_WINDOW      5        /* [PROVISÓRIO] nº de amostras da mediana N_med (máx 15)     */
#define OCC_VALID_MS           60000    /* [PROVISÓRIO] validade da contagem [ms] (doc não define)   */

/* ------------------- TEMPORIZAÇÃO DO FUZZY (fonte única das validades) --------------- */
#define FUZZY_PERIOD_S         150      /* período de publicação do Fuzzy no servidor [s] (ver [SYNC] "intervalo") */
#define FUZZY_LATENCY_S        40       /* atraso servidor -> central [s] (ver [SYNC] "idade")                     */
#define FUZZY_MARGIN_S         20       /* folga [s]                                                               */
#define FUZZY_LOSS_TOLERATED   1        /* Fuzzy seguidos que podem se perder sem cair em DEGRADADO                */

/* Validade = (perdas+1)·período + latência + folga = 360 s. A idade normal fica entre 40 e 190 s. */
#define FUZZY_VALID_MS         (((FUZZY_LOSS_TOLERATED + 1) * FUZZY_PERIOD_S + FUZZY_LATENCY_S + FUZZY_MARGIN_S) * 1000)
#define FUZZY_LEVEL_MIN        0.0f     /* faixa aceita do campo "level" recebido (fora disso é descartado) */
#define FUZZY_LEVEL_MAX        100.0f

/* ------------------------ L -> SETPOINT (faixa aceita pelos Splits) ------------------ */
#define CTRL_L_MIN             0.0f     /* limites de L_final [pontos]                               */
#define CTRL_L_MAX             100.0f
#define CTRL_T_MIN_C           20       /* [PROVISÓRIO] setpoint mínimo [°C]                         */
#define CTRL_T_MAX_C           26       /* [PROVISÓRIO] setpoint máximo [°C]                         */
#define CTRL_SETPOINT_SAFE_C   23       /* setpoint seguro enviado pelo IR em DEGRADADO (Fuzzy inválido) [°C] */

/* ------------------- PUBLICAÇÃO DO SETPOINT ACIONADO PELO IR NO BANCO ------------------------- */
#define DB_PUBLISH_PERIOD_S     20      /* reenvia ao banco o setpoint aplicado pelo IR a cada N s */

/* ------------------------------- LOG DO TERMINAL (malha) ----------------------------- */
#define CTRL_LOG_PERIOD_S      30       /* período [s] das linhas [CTRL] e [IR] quando o Fuzzy está atrasado ou em DEGRADADO */
#define CTRL_LOG_WARN_BEFORE_S (FUZZY_VALID_MS / 1000 - (FUZZY_PERIOD_S + FUZZY_LATENCY_S + FUZZY_MARGIN_S))
                                        /* = 150 s: o aviso de atraso começa na idade PERIOD+LATENCY+MARGIN (210 s) */

/* ------------------------------------ POLÍTICA IR ------------------------------------ */
#define IR_HYST_POINTS          8.0f    /* histerese: só envia se |L_final − L_aplicado| >= isto [pontos] */
#define IR_MIN_INTERVAL_S       FUZZY_PERIOD_S   /* intervalo mínimo entre quadros [s]; volte a 180 se o split exigir */
#define IR_MAX_STEP_C           1       /* passo máximo por comando [°C]                               */
#define IR_SEND_COUNT           2       /* nº de emissões do quadro IR a cada setpoint enviado (mesma saída/GPIO)   */
#define IR_SEND_GAP_MS          200     /* [PROVISÓRIO] pausa entre uma emissão e a seguinte [ms]                   */
#define IR_JUMP_DIRECT_C        2       /* se |alvo − aplicado| > isto [°C], envia o alvo de uma vez, sem passo */
#define IR_TURMA_DL_FF          15.0f   /* [PROVISÓRIO] ΔL_ff >= isto = entrada de turma [pontos]      */
#define IR_TURMA_MIN_INTERVAL_S 60      /* [PROVISÓRIO] intervalo mínimo na entrada de turma [s]       */
#define IR_TURMA_RELAX_STEP     0       /* [ABERTO] 1 = na entrada de turma o passo máximo é ignorado  */
