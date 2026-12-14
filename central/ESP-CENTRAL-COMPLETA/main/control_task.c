#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "control_task.h"
#include "control_calc.h"
#include "control_params.h"
#include "occupancy_receiver.h"
#include "fuzzy_receiver.h"
#include "ir_policy.h"
#include "ir_sender.h"
#include "mqtt_publisher.h"
#include "log_colors.h"
#include "time_sync.h"

static const char *TAG = "CTRL";
static const char *TAG_IR = "IR";
static const char *TAG_DB = "MQTT";
static const char *TAG_SYNC = "SYNC";

static SemaphoreHandle_t s_mutex;
static control_state_t   s_state;
static bool              s_has_state;
static TaskHandle_t      s_task;

// Envio periódico ao banco
static bool              s_db_sent_once;
static uint64_t          s_db_last_pub_ms;   // monotônico (esp_timer)

static ir_policy_t       s_ir;
static bool              s_ir_enabled;   // false se o driver IR não iniciou

static const char *mode_str(ctrl_mode_t m)
{
    switch (m) {
    case CTRL_MODE_FULL:     return "COMPLETO";
    case CTRL_MODE_NO_OCC:   return "SEM_OCUP";
    case CTRL_MODE_DEGRADED: return "DEGRADADO";
    }
    return "?";
}

/* Coleta, feed-forward, combinação com o Fuzzy e conversão em setpoint */
static void control_step(control_state_t *st, uint64_t *fuzzy_ts_ms, float dt_s)
{
    occupancy_snapshot_t o;
    fuzzy_snapshot_t     f;

    // α = 1 − e^(−dt/τ) vale para qualquer dt, então o passo pode ser periódico ou por evento
    occupancy_lag_step(dt_s);

    st->occ_valid   = occupancy_get_snapshot(&o);
    st->fuzzy_valid = fuzzy_get_snapshot(&f);
    st->fuzzy_age_ms = f.age_ms;
    st->people = o.people;
    st->n_med  = o.n_med;
    st->n_lag  = o.n_lag;
    *fuzzy_ts_ms = f.ts_ms;

    if (!st->fuzzy_valid) {
        // Sem Fuzzy válido não há base para L: o setpoint seguro também vai pelo IR (ir_cycle)
        st->mode = CTRL_MODE_DEGRADED;
        st->l_fuzzy = st->dl_ff = st->l_final = NAN;
        st->setpoint_c = CTRL_SETPOINT_SAFE_C;
        return;
    }
    st->l_fuzzy = f.level;

    // Sem ocupação válida: ΔL_ff = 0
    st->dl_ff = st->occ_valid ? ctrl_calc_dl_ff(o.n_med, o.n_lag) : 0.0f;
    st->mode  = st->occ_valid ? CTRL_MODE_FULL : CTRL_MODE_NO_OCC;

    st->l_final    = ctrl_calc_l_final(st->l_fuzzy, st->dl_ff);
    st->setpoint_c = ctrl_calc_setpoint(st->l_final);
}

/* Política IR: decide e, se for o caso, envia o setpoint aos Splits. Em DEGRADADO envia o setpoint seguro. */
static bool ir_cycle(control_state_t *st, bool log_due)
{
    bool frame_sent = false;
    static int       last_pending_c = -1;
    static TickType_t last_fail_warn;

    if (s_ir_enabled) {
        uint64_t now_ms = (uint64_t)(esp_timer_get_time() / 1000);
        ir_decision_t d = ir_policy_decide(&s_ir, now_ms, st->fuzzy_valid, st->l_final, st->dl_ff, st->setpoint_c);

        if (d.send) {
            bool had_ref = s_ir.known;
            float old_ref = s_ir.l_applied;
            if (ir_sender_send_setpoint(d.temp_c)) {
                ir_policy_commit(&s_ir, &d, now_ms, st->l_final);
                frame_sent = true;
                last_pending_c = -1;
                if (d.why == IR_WHY_DEGRADED) {
                    LOGC_I(LOGC_BLUE, TAG_IR, "Quadro enviado: %d C | motivo=%s | Fuzzy invalido/ausente",
                             d.temp_c, ir_why_str(d.why));
                } else if (had_ref) {
                    LOGC_I(LOGC_BLUE, TAG_IR, "Quadro enviado: %d C | motivo=%s | alvo=%d C | L_final=%.1f L_ref_anterior=%.1f",
                             d.temp_c, ir_why_str(d.why), d.target_c, (double)st->l_final, (double)old_ref);
                } else {
                    LOGC_I(LOGC_BLUE, TAG_IR, "Quadro enviado: %d C | motivo=%s | L_final=%.1f",
                             d.temp_c, ir_why_str(d.why), (double)st->l_final);
                }
            } else if (last_fail_warn == 0 || (xTaskGetTickCount() - last_fail_warn) >= pdMS_TO_TICKS(30000)) {
                last_fail_warn = xTaskGetTickCount();
                ESP_LOGW(TAG_IR, "Quadro de %d C NAO enviado (driver indisponivel/fila cheia); nova tentativa no proximo ciclo", d.temp_c);
            }
        } else if (d.why == IR_WHY_GUARD) {
            if (log_due || d.target_c != last_pending_c) {
                last_pending_c = d.target_c;
                LOGC_I(LOGC_WHITE, TAG_IR, "Setpoint %d C pendente (aplicado %d C): %s, faltam %lu s",
                         d.target_c, s_ir.applied_c, ir_why_str(d.why), (unsigned long)d.wait_s);
            }
        } else {
            last_pending_c = -1;
            // Sem envio: o motivo sai junto da linha [CTRL]
            if (log_due) switch (d.why) {
            case IR_WHY_IDLE:
                LOGC_I(LOGC_WHITE, TAG_IR, "Sem envio: setpoint calculado %d C == aplicado %d C (nada a mudar)",
                         d.target_c, s_ir.applied_c);
                break;
            case IR_WHY_HYST:
                LOGC_I(LOGC_WHITE, TAG_IR, "Sem envio: alvo %d C, aplicado %d C, %s (|L_final %.1f - L_ref %.1f| < %.1f)",
                         d.target_c, s_ir.applied_c, ir_why_str(d.why), (double)st->l_final,
                         (double)s_ir.l_applied, (double)IR_HYST_POINTS);
                break;
            case IR_WHY_NO_FUZZY:
                LOGC_I(LOGC_WHITE, TAG_IR, "Sem envio: %s (setpoint seguro %d C ja aplicado)", ir_why_str(d.why),
                         s_ir.applied_c);
                break;
            default:
                break;
            }
        }
    }

    st->ir_applied_c = s_ir.known ? s_ir.applied_c : 0;
    st->ir_l_applied = s_ir.l_applied;
    return frame_sent;
}

/* Publica no banco o setpoint efetivamente acionado pelo IR (st->ir_applied_c), nunca o calculado.
 * Gatilhos: IR acionou um quadro, chegou Fuzzy novo, ou passaram DB_PUBLISH_PERIOD_S desde o último envio.
 * Sem nenhum quadro acionado (estado do Split desconhecido), não publica. */
static void db_cycle(const control_state_t *st, bool new_fuzzy, bool ir_sent, uint64_t now_ms)
{
    static TickType_t last_db_warn;
    static uint32_t   db_sent;

    if (st->ir_applied_c == 0) return;

    bool periodic = !s_db_sent_once || (now_ms - s_db_last_pub_ms) >= (uint64_t)DB_PUBLISH_PERIOD_S * 1000u;
    if (!ir_sent && !new_fuzzy && !periodic) return;

    char json[MQTT_JSON_BUF_SIZE];
    mqtt_pub_result_t pr = mqtt_publisher_publish_setpoint(st->ir_applied_c, time_sync_unix_ms(), json);
    if (pr == MQTT_PUB_OK) {
        s_db_sent_once = true;
        s_db_last_pub_ms = now_ms;
        db_sent++;
        LOGC_I(LOGC_CYAN, TAG_DB, "[BANCO] setpoint aplicado pelo IR #%lu enviado (%s; calculado=%d C): %s",
                 (unsigned long)db_sent, ir_sent ? "IR acionado" : (new_fuzzy ? "Fuzzy novo" : "periodico"),
                 st->setpoint_c, json);
    } else if (last_db_warn == 0 || (xTaskGetTickCount() - last_db_warn) >= pdMS_TO_TICKS(30000)) {
        last_db_warn = xTaskGetTickCount();
        ESP_LOGW(TAG_DB, "[BANCO] setpoint aplicado %d C NAO enviado ao banco: %s (nova tentativa no proximo tick)",
                 st->ir_applied_c, mqtt_pub_result_str(pr));
    }
}

/* Quanto a task pode dormir: até o tick de segurança ou o próximo envio periódico ao banco, o que vier antes. */
static uint32_t wait_ms(uint64_t now_ms)
{
    uint32_t w = (uint32_t)CTRL_PERIOD_S * 1000u;
    if (s_db_sent_once) {
        uint64_t due = s_db_last_pub_ms + (uint64_t)DB_PUBLISH_PERIOD_S * 1000u;
        if (due > now_ms && (due - now_ms) < w) w = (uint32_t)(due - now_ms);
    }
    return w;
}

static inline uint64_t mono_ms(void) { return (uint64_t)(esp_timer_get_time() / 1000); }

static void control_task(void *pvParameters)
{
    ESP_LOGI(TAG, "control_task rodando no Core %d (acorda na chegada de dado novo; tick de seguranca %d s)",
             (int)xPortGetCoreID(), CTRL_PERIOD_S);

    bool        printed = false;
    ctrl_mode_t last_mode = CTRL_MODE_DEGRADED;
    int         last_sp = 0;
    uint64_t    last_fuzzy_ts = 0;
    uint64_t    last_step_ms = mono_ms();
    uint64_t    last_periodic_log_ms = 0;
    bool        was_attention = false;

    while (1) {
        if (ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(wait_ms(mono_ms()))) > 0) {
            vTaskDelay(pdMS_TO_TICKS(CTRL_EVENT_COALESCE_MS));
            (void)ulTaskNotifyTake(pdTRUE, 0);
        }

        uint64_t now_ms = mono_ms();
        float dt_s = (float)(now_ms - last_step_ms) / 1000.0f;
        last_step_ms = now_ms;

        control_state_t st = {0};
        uint64_t fuzzy_ts;
        control_step(&st, &fuzzy_ts, dt_s);

        // Imprime a cada Fuzzy novo e, com o Fuzzy atrasado ou em DEGRADADO, a cada CTRL_LOG_PERIOD_S.
        // Mudança de modo ou de setpoint imprime na hora (print_set, abaixo).
        bool new_fuzzy   = st.fuzzy_valid && fuzzy_ts != last_fuzzy_ts;
        if (new_fuzzy) {
            // Confere período e latência reais do Fuzzy
            if (last_fuzzy_ts != 0) {
                LOGC_I(LOGC_WHITE, TAG_SYNC, "Fuzzy novo: idade na chegada=%lu s | intervalo desde o anterior=%lu s (esperado: idade~%d s, intervalo~%d s)",
                         (unsigned long)(st.fuzzy_age_ms / 1000u), (unsigned long)((fuzzy_ts - last_fuzzy_ts) / 1000u),
                         FUZZY_LATENCY_S, FUZZY_PERIOD_S);
            } else {
                LOGC_I(LOGC_WHITE, TAG_SYNC, "1o Fuzzy: idade na chegada=%lu s (esperado ~%d s)",
                         (unsigned long)(st.fuzzy_age_ms / 1000u), FUZZY_LATENCY_S);
            }
        }
        if (st.fuzzy_valid) last_fuzzy_ts = fuzzy_ts;
        bool near_expiry = st.fuzzy_valid &&
                           st.fuzzy_age_ms >= (FUZZY_VALID_MS - (uint32_t)CTRL_LOG_WARN_BEFORE_S * 1000u);
        bool attention   = near_expiry || !st.fuzzy_valid;
        bool periodic    = false;
        if (attention && (!was_attention || (now_ms - last_periodic_log_ms) >= (uint64_t)CTRL_LOG_PERIOD_S * 1000u)) {
            periodic = true;
            last_periodic_log_ms = now_ms;
        }
        was_attention = attention;
        bool log_due = new_fuzzy || periodic;

        bool print_set = log_due || !printed || st.mode != last_mode || st.setpoint_c != last_sp;
        if (print_set) {
            printed = true;
            last_mode = st.mode;
            last_sp = st.setpoint_c;

            if (st.mode == CTRL_MODE_DEGRADED) {
                ESP_LOGW(TAG, "modo=%s (Fuzzy invalido/ausente) | setpoint seguro=%d C",
                         mode_str(st.mode), st.setpoint_c);
            } else {
                LOGC_I(LOGC_WHITE, TAG, "modo=%s | L_fuzzy=%.2f | people=%ld N_med=%.1f N_lag=%.2f -> dL_ff=%+.2f | L_final=%.2f | setpoint=%d C",
                         mode_str(st.mode), (double)st.l_fuzzy, (long)st.people, (double)st.n_med,
                         (double)st.n_lag, (double)st.dl_ff, (double)st.l_final, st.setpoint_c);
            }
        }

        bool ir_sent = ir_cycle(&st, print_set);
        db_cycle(&st, new_fuzzy, ir_sent, now_ms);

        xSemaphoreTake(s_mutex, portMAX_DELAY);
        s_state = st;
        s_has_state = true;
        xSemaphoreGive(s_mutex);

        // Fuzzy ainda válido, porém atrasado
        if (periodic && near_expiry) {
            uint32_t left_s = (FUZZY_VALID_MS > st.fuzzy_age_ms) ? (FUZZY_VALID_MS - st.fuzzy_age_ms) / 1000u : 0u;
            ESP_LOGW(TAG, "Fuzzy atrasado: %lu s de idade (normal ate ~%d s); faltam %lu s para o modo DEGRADADO (validade %d s)",
                     (unsigned long)(st.fuzzy_age_ms / 1000u), FUZZY_PERIOD_S + FUZZY_LATENCY_S,
                     (unsigned long)left_s, FUZZY_VALID_MS / 1000);
        }
    }
}

esp_err_t control_task_start(void)
{
    s_mutex = xSemaphoreCreateMutex();
    if (s_mutex == NULL) return ESP_ERR_NO_MEM;

    ir_policy_init(&s_ir);
    s_ir_enabled = ir_sender_start();
    if (!s_ir_enabled) ESP_LOGE(TAG, "IR indisponivel: a malha segue SEM enviar quadros aos Splits");

    return xTaskCreatePinnedToCore(control_task, "control", 6144, NULL, 3, &s_task, 1) == pdPASS ? ESP_OK : ESP_FAIL;
}

void control_task_notify(void)
{
    TaskHandle_t t = s_task;
    if (t != NULL) xTaskNotifyGive(t);
}

bool control_get_state(control_state_t *out)
{
    xSemaphoreTake(s_mutex, portMAX_DELAY);
    *out = s_state;
    bool has = s_has_state;
    xSemaphoreGive(s_mutex);
    return has;
}
