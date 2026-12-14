#pragma once
/* Filtro da contagem de pessoas (lógica pura, sem IDF -> testável no PC).
 *
 *   N_med = mediana das últimas `window` amostras de people      (atualiza a cada amostra recebida)
 *   N_lag = passa-baixas de 1ª ordem de N_med, constante τ_n     (atualiza a cada CICLO de controle)
 *           N_lag[k] = N_lag[k-1] + α·(N_med − N_lag[k-1]),   α = 1 − e^(−T_s/τ_n)
 *
 * Os dois passos são independentes: N_lag avança no ritmo fixo do controle (T_s = 5 s),
 * usando o último N_med conhecido, mesmo que a contagem chegue raramente.
 * A ordem das amostras é decidida pelo ts_ms (fonte da verdade do tempo).
 */
#include <stdbool.h>
#include <stdint.h>

#define OCC_FILTER_MAX_WINDOW  15

typedef struct {
    int32_t  buf[OCC_FILTER_MAX_WINDOW];   // anel com as últimas amostras
    uint8_t  window, count, head;
    float    tau_s;
    float    n_med, n_lag;
    uint64_t last_ts_ms;
    bool     primed;                        // já recebeu a 1ª amostra
} occ_filter_t;

void occ_filter_init(occ_filter_t *f, uint8_t window, float tau_s);

/* Insere uma amostra e recalcula N_med. Retorna false (e não altera nada) se ts_ms não for
 * MAIS NOVO que o da última amostra aceita (duplicada/fora de ordem).
 * Na 1ª amostra N_lag = N_med (sem transitório). NÃO mexe em N_lag nas demais. */
bool occ_filter_push(occ_filter_t *f, int32_t people, uint64_t ts_ms);

/* Avança N_lag em dt_s segundos (chamar uma vez por ciclo de controle, dt_s = T_s).
 * Sem efeito enquanto não houver nenhuma amostra. */
void occ_filter_step(occ_filter_t *f, float dt_s);
