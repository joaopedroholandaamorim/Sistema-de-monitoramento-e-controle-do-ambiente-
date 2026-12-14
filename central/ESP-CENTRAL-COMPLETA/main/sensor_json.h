#pragma once
/* Montagem do payload JSON de sensores (sem dependência de IDF -> testável no PC).
 * Formato exigido pelo guia (campos numéricos SEM aspas, timestamp em Unix ms):
 *   {"node":1,"temp":25.30,"umid":60.10,"lumi":73.45,"ts_ms":1767225600000}
 * (lumi = luminosidade em %, double: 0 = sem luz, 100 = luz máxima)
 */
#include <stddef.h>
#include <stdint.h>

/* Payload do setpoint enviado ao IR: {"setpoint":20,"ts_ms":1767225600000}
 * Retorna o nº de bytes escritos (sem o '\0') ou -1 (buffer pequeno / ts_ms == 0). */
int setpoint_json_build(char *buf, size_t buf_len, int setpoint_c, uint64_t ts_ms);

/* Retorna o nº de bytes escritos (sem contar o '\0') ou -1 se:
 *  - buffer pequeno demais, ou
 *  - temp/umidade/lumi não é um número finito (NaN/Inf geraria JSON inválido). */
int sensor_json_build(char *buf, size_t buf_len,
                      uint8_t node, float temp_c, float umidade_pct,
                      double lumi_pct, uint64_t ts_ms);
