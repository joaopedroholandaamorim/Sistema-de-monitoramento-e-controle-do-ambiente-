#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <math.h>
#include "freertos/FreeRTOS.h"

#define AHT10_FULL_SCALE   1048576.0f   // 2^20
#define AHT10_RAW_MAX      1048575.0f   // maior contagem de 20 bits
#define SENSOR_QUEUE_LEN   10

#define WSN_PAYLOAD_SIZE   16           // payload estático no ar (11 úteis + 5 de padding zerado)
#define WSN_ID_MIN         1
#define WSN_ID_MAX         6

// Payload bruto vindo do STM32 -- idêntico ao SensorData_t do nó (wsn_packet.h do Arduino).
// ATENÇÃO: temperatura e umidade chegam como FLOAT IEEE-754 contendo a CONTAGEM BRUTA de
// 20 bits do AHT10 (0..1048575). NÃO são uint32_t: ler como inteiro dá valores gigantes
// e fazia todo pacote ser descartado como "inválido".
typedef struct __attribute__((packed)) {
    uint8_t  board_id;
    float    temp_raw;    // contagem bruta S_T  (20 bits) guardada em float
    float    hum_raw;     // contagem bruta S_RH (20 bits) guardada em float
    uint16_t adc_raw;     // LDR 12 bits
} SensorRawPayload_t;

_Static_assert(sizeof(SensorRawPayload_t) == 11, "layout diferente do STM32");
_Static_assert(sizeof(SensorRawPayload_t) <= WSN_PAYLOAD_SIZE, "struct excede o payload do nRF24");

// Item da fila Core 0 -> Core 1 (já convertido)
typedef struct {
    uint8_t  board_id;
    float    temperature_c;
    float    humidity_pct;
    uint16_t adc_raw;        // leitura bruta do ADC do LDR (0..4095) -- só para log local
    double   lumi_pct;       // luminosidade em % (0 = sem luz, 100 = luz máxima), convertida de adc_raw
    uint32_t rx_uptime_ms;   // ms desde o boot (só para log local)
    uint64_t ts_ms;          // Unix time em ms (NTP) no instante da recepção; 0 = relógio ainda não sincronizado
} SensorReading_t;

// Contagem bruta válida: não-NaN e 0..1048575 (20 bits).
static inline bool aht10_raw_ok(float raw)          { return !isnan(raw) && raw >= 0.0f && raw <= AHT10_RAW_MAX; }

// Fórmulas do datasheet do AHT10 (mesmas do gateway Arduino):
//   UR [%]  = raw_h / 2^20 * 100
//   T  [°C] = raw_t / 2^20 * 200 - 50
static inline float aht10_raw_to_celsius(float s_t)  { return (s_t  / AHT10_FULL_SCALE) * 200.0f - 50.0f; }
static inline float aht10_raw_to_rh_pct(float s_rh)  { return (s_rh / AHT10_FULL_SCALE) * 100.0f; }

// ---- LDR -> luminosidade [%] --------------------------------------------------------------
// O nó envia a leitura BRUTA do ADC (0..4095), não a resistência. O sentido depende da ligação do LDR no divisor:
//   LDR no GND (resistor ao VCC): luz forte -> R baixa -> tensão BAIXA -> ADC BAIXO  => DARK alto, BRIGHT baixo (padrão abaixo)
//   LDR no VCC (resistor ao GND): luz forte -> R baixa -> tensão ALTA  -> ADC ALTO   => DARK baixo, BRIGHT alto
// Calibre com as leituras reais: LDR_ADC_DARK = valor com o sensor tampado (0 %), LDR_ADC_BRIGHT = valor com luz
// máxima do ambiente (100 %). Fora desse intervalo o resultado é limitado a 0..100.
#ifndef LDR_ADC_DARK
#define LDR_ADC_DARK     4095     // ADC com escuro total  -> 0 %
#endif
#ifndef LDR_ADC_BRIGHT
#define LDR_ADC_BRIGHT   0        // ADC com luz máxima    -> 100 %
#endif

static inline double ldr_adc_to_pct(uint16_t raw)
{
    const double dark = (double)LDR_ADC_DARK, bright = (double)LDR_ADC_BRIGHT;
    if (dark == bright) return 0.0;
    double pct = ((double)raw - dark) / (bright - dark) * 100.0;
    return pct <= 0.0 ? 0.0 : (pct > 100.0 ? 100.0 : pct);   // "<= 0" também elimina o -0.0
}

// Task do Core 1 (consumidor da fila)
void serial_print_task(void *pvParameters);
