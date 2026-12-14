#include <math.h>
#include <string.h>
#include "occupancy_filter.h"

void occ_filter_init(occ_filter_t *f, uint8_t window, float tau_s)
{
    memset(f, 0, sizeof(*f));
    if (window < 1) window = 1;
    if (window > OCC_FILTER_MAX_WINDOW) window = OCC_FILTER_MAX_WINDOW;
    f->window = window;
    f->tau_s  = tau_s;
}

/* Mediana das `count` amostras do anel (par: média dos dois centrais). */
static float median(const occ_filter_t *f)
{
    int32_t t[OCC_FILTER_MAX_WINDOW];
    memcpy(t, f->buf, sizeof(int32_t) * f->count);
    for (int i = 1; i < f->count; i++) {                 // insertion sort (n <= 15)
        int32_t v = t[i];
        int j = i - 1;
        while (j >= 0 && t[j] > v) { t[j + 1] = t[j]; j--; }
        t[j + 1] = v;
    }
    int n = f->count;
    return (n & 1) ? (float)t[n / 2] : ((float)t[n / 2 - 1] + (float)t[n / 2]) / 2.0f;
}

bool occ_filter_push(occ_filter_t *f, int32_t people, uint64_t ts_ms)
{
    if (f->primed && ts_ms <= f->last_ts_ms) return false;   // ts_ms manda: só aceita mais novo

    f->buf[f->head] = people;
    f->head = (uint8_t)((f->head + 1) % f->window);
    if (f->count < f->window) f->count++;

    f->n_med = median(f);

    if (!f->primed) {
        f->n_lag  = f->n_med;                                 // inicialização sem transitório
        f->primed = true;
    }
    f->last_ts_ms = ts_ms;
    return true;
}

void occ_filter_step(occ_filter_t *f, float dt_s)
{
    if (!f->primed || dt_s <= 0.0f) return;
    float alpha = 1.0f - expf(-dt_s / f->tau_s);             // α = 1 − e^(−T_s/τ_n)
    f->n_lag   += alpha * (f->n_med - f->n_lag);
}
