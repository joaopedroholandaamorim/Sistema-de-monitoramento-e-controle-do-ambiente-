#pragma once
/* Sincronização de relógio via NTP (SNTP) e leitura de Unix time em milissegundos. */
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

/* Inicia o SNTP (chamar DEPOIS de obter IP). Não bloqueia. */
esp_err_t time_sync_start(void);

/* Espera a 1ª sincronização. Retorna true se sincronizou dentro do timeout. */
bool time_sync_wait(uint32_t timeout_ms);

/* Unix time em ms (campo ts_ms do guia). Retorna 0 se o relógio ainda NÃO foi
 * sincronizado -- seguro de chamar de qualquer Core. */
uint64_t time_sync_unix_ms(void);
