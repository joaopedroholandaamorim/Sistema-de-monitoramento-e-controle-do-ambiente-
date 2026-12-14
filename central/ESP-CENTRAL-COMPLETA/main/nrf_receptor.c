#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_log.h"
#include "log_colors.h"

#include "freertos/queue.h"
#include "esp_timer.h"
#include "sensor_types.h"
#include "network_task.h"
#include "time_sync.h"

// ===== Pinagem do nRF24L01 =====
#define MOSI 23
#define MISO 19
#define SCK  18
#define CE   16
#define CSN  17

// ===== Comandos nRF24 =====
#define NRF_W_REGISTER    0x20
#define NRF_R_REGISTER    0x00
#define NRF_R_RX_PAYLOAD  0x61
#define NRF_FLUSH_TX      0xE1
#define NRF_FLUSH_RX      0xE2

// ===== Registradores =====
#define REG_CONFIG      0x00
#define REG_EN_AA       0x01
#define REG_EN_RXADDR   0x02
#define REG_SETUP_AW    0x03
#define REG_SETUP_RETR  0x04
#define REG_RF_CH       0x05
#define REG_RF_SETUP    0x06
#define REG_STATUS      0x07
#define REG_RX_ADDR_P1  0x0B
#define REG_RX_PW_P1    0x12
#define REG_FIFO_STATUS 0x17
#define REG_DYNPD       0x1C
#define REG_FEATURE     0x1D

// ===== Parâmetros idênticos ao nó STM32 =====
#define RF_CHANNEL      0x5A
#define PAYLOAD_SIZE    WSN_PAYLOAD_SIZE   // 16 bytes (definido em sensor_types.h)
#define CONFIG_RX_CRC8  0x0B   // EN_CRC=1, CRCO=0 (CRC 8 bits), PWR_UP=1, PRIM_RX=1
#define RF_SETUP_250K   0x26   // 250 kbps, 0 dBm

static const char *TAG = "NRF24_RX";

#define NRF_CHECK_PERIOD_MS   10000   // a saúde do chip continua sendo verificada a cada 10 s
#define NRF_STATUS_PRINT_MS   20000   // mas o [STATUS] só é impresso a cada 20 s
spi_device_handle_t dev;

// ================= SPI BASE =================
static uint8_t nrf_read_reg(uint8_t reg) {
    spi_transaction_t t;
    uint8_t tx[2] = {(uint8_t)(NRF_R_REGISTER | reg), 0xFF};
    uint8_t rx[2] = {0};
    memset(&t, 0, sizeof(t));
    t.length = 16;
    t.tx_buffer = tx;
    t.rx_buffer = rx;
    ESP_ERROR_CHECK(spi_device_transmit(dev, &t));
    return rx[1];
}

static void nrf_write_reg(uint8_t reg, uint8_t value) {
    spi_transaction_t t;
    uint8_t tx[2] = {(uint8_t)(NRF_W_REGISTER | reg), value};
    memset(&t, 0, sizeof(t));
    t.length = 16;
    t.tx_buffer = tx;
    ESP_ERROR_CHECK(spi_device_transmit(dev, &t));
}

static void nrf_write_address(uint8_t reg, const uint8_t *addr) {
    spi_transaction_t t;
    uint8_t tx[6];
    tx[0] = NRF_W_REGISTER | reg;
    memcpy(&tx[1], addr, 5);
    memset(&t, 0, sizeof(t));
    t.length = 48;
    t.tx_buffer = tx;
    ESP_ERROR_CHECK(spi_device_transmit(dev, &t));
}

static void nrf_command(uint8_t cmd) {
    spi_transaction_t t;
    memset(&t, 0, sizeof(t));
    t.length = 8;
    t.tx_buffer = &cmd;
    ESP_ERROR_CHECK(spi_device_transmit(dev, &t));
}

static void nrf_read_payload(uint8_t *buffer, uint8_t len) {
    spi_transaction_t t;
    uint8_t tx[33] = {0};
    uint8_t rx[33] = {0};
    tx[0] = NRF_R_RX_PAYLOAD;
    memset(&t, 0, sizeof(t));
    t.length = (len + 1) * 8;
    t.tx_buffer = tx;
    t.rx_buffer = rx;
    ESP_ERROR_CHECK(spi_device_transmit(dev, &t));
    memcpy(buffer, &rx[1], len);
}

// ================= CONFIGURAÇÃO =================
static void nrf_init_rx(void) {
    const uint8_t addr[5] = {0xE7, 0xE7, 0xE7, 0xE7, 0xE7};   // GW_ADDR do STM32

    gpio_set_direction(CE, GPIO_MODE_OUTPUT);
    gpio_set_level(CE, 0);
    vTaskDelay(pdMS_TO_TICKS(100));            // chip estabiliza após energizar

    nrf_write_reg(REG_CONFIG, 0x08);           // power down, CRC 8 bits
    vTaskDelay(pdMS_TO_TICKS(5));

    nrf_write_reg(REG_EN_AA, 0x3F);            // auto-ack em todos os pipes (STM usa EN_AA=1)
    nrf_write_reg(REG_EN_RXADDR, 0x02);        // só pipe 1 (igual ao RF24 que funcionou)
    nrf_write_reg(REG_SETUP_AW, 0x03);         // endereço de 5 bytes
    nrf_write_reg(REG_SETUP_RETR, 0x5F);
    nrf_write_reg(REG_RF_CH, RF_CHANNEL);      // canal 0x5A
    nrf_write_reg(REG_RF_SETUP, RF_SETUP_250K);// 250 kbps
    nrf_write_address(REG_RX_ADDR_P1, addr);   // E7E7E7E7E7
    nrf_write_reg(REG_RX_PW_P1, PAYLOAD_SIZE); // 16 bytes estáticos
    nrf_write_reg(REG_DYNPD, 0x00);            // sem payload dinâmico
    nrf_write_reg(REG_FEATURE, 0x00);

    nrf_command(NRF_FLUSH_RX);
    nrf_command(NRF_FLUSH_TX);
    nrf_write_reg(REG_STATUS, 0x70);           // limpa RX_DR, TX_DS, MAX_RT

    nrf_write_reg(REG_CONFIG, CONFIG_RX_CRC8); // power up + RX + CRC 8 bits
    vTaskDelay(pdMS_TO_TICKS(5));              // Tpd2stby (~1.5 ms)

    gpio_set_level(CE, 1);                     // começa a escutar
    vTaskDelay(pdMS_TO_TICKS(2));

    // Leitura de volta para validar SPI/fiação
    LOGC_I(LOGC_MAGENTA, TAG, "CONFIG=0x%02X (esperado 0x0B) | RF_CH=0x%02X (esperado 0x5A) | RF_SETUP=0x%02X (esperado 0x26) | STATUS=0x%02X",
             nrf_read_reg(REG_CONFIG), nrf_read_reg(REG_RF_CH),
             nrf_read_reg(REG_RF_SETUP), nrf_read_reg(REG_STATUS));
    LOGC_I(LOGC_MAGENTA, TAG, "NRF24 RX pronto e escutando o STM32...");
}

// ================= RECEPÇÃO =================
#define MAX_READS_PER_LOOP        3      // FIFO RX tem 3 níveis (evita loop infinito se MISO travar em 0)
#define RECOVER_MIN_INTERVAL_MS   1000   // evita loop de reinit/spam serial

static bool is_all_zero(const uint8_t *buf, size_t len) {
    for (size_t i = 0; i < len; i++) if (buf[i] != 0) return false;
    return true;
}

// Confere REGISTRADORES do chip: um chip resetado volta ao canal 2 / 1 Mbps.
static bool nrf_config_ok(void) {
    return nrf_read_reg(REG_CONFIG)   == CONFIG_RX_CRC8 &&
           nrf_read_reg(REG_RF_CH)    == RF_CHANNEL     &&
           nrf_read_reg(REG_RF_SETUP) == RF_SETUP_250K;
}

// Retorna NULL se o pacote é coerente; senão, o motivo da suspeita (mesmas regras do Arduino).
static const char *validate_packet(const uint8_t *raw, const SensorRawPayload_t *p) {
    if (p->board_id < WSN_ID_MIN || p->board_id > WSN_ID_MAX)
        return "board_id fora da faixa esperada";
    if (!aht10_raw_ok(p->temp_raw))
        return "contagem bruta de temperatura fora de 0..1048575 (20 bits)";
    if (!aht10_raw_ok(p->hum_raw))
        return "contagem bruta de umidade fora de 0..1048575 (20 bits)";
    float t  = aht10_raw_to_celsius(p->temp_raw);
    float rh = aht10_raw_to_rh_pct(p->hum_raw);
    if (t < -40.0f || t > 85.0f)
        return "temperatura convertida fora de -40..85 C (faixa do AHT10)";
    if (rh < 0.0f || rh > 100.0f)
        return "umidade convertida fora de 0..100 %";
    if (p->adc_raw > 4095)
        return "adc_raw > 4095 (ADC do STM32 e de 12 bits)";
    for (size_t i = sizeof(SensorRawPayload_t); i < PAYLOAD_SIZE; i++) {
        if (raw[i] != 0)
            return "padding nao zerado (layout da struct divergente?)";
    }
    return NULL;
}

static void nrf_receive_task(void *pvParameters) {
    QueueHandle_t q = (QueueHandle_t)pvParameters;
    uint8_t raw[PAYLOAD_SIZE];
    SensorRawPayload_t payload;
    SensorReading_t reading;
    uint32_t total = 0, descartados = 0, zeros = 0, fila_cheia = 0, reinit = 0;
    TickType_t last_status  = xTaskGetTickCount();   // verificação de saúde do chip (a cada NRF_CHECK_PERIOD_MS)
    TickType_t last_print   = xTaskGetTickCount();   // impressão do [STATUS] (a cada NRF_STATUS_PRINT_MS)
    TickType_t last_recover = 0;

    ESP_LOGI(TAG, "nrf_receive_task rodando no Core %d", (int)xPortGetCoreID());

    while (1) {
        bool zero_seen = false;
        uint8_t reads = 0;

        // Consulta o FIFO direto (RX_EMPTY = bit 0) em vez de depender só do flag RX_DR.
        while (reads < MAX_READS_PER_LOOP && !(nrf_read_reg(REG_FIFO_STATUS) & 0x01)) {
            nrf_read_payload(raw, PAYLOAD_SIZE);
            nrf_write_reg(REG_STATUS, 0x40);               // limpa RX_DR (antes de reler o FIFO)
            reads++;

            if (is_all_zero(raw, PAYLOAD_SIZE)) {          // nunca é válido (board_id >= 1)
                zeros++;
                zero_seen = true;
                continue;
            }

            // Cópia segura do payload (struct packed, float IEEE-754 little-endian = igual ao STM32)
            memcpy(&payload, raw, sizeof(payload));
            total++;

            const char *warn = validate_packet(raw, &payload);
            if (warn) {
                descartados++;
                ESP_LOGW(TAG, "Payload descartado: %s", warn);
                ESP_LOG_BUFFER_HEX_LEVEL(TAG, raw, PAYLOAD_SIZE, ESP_LOG_WARN);
                continue;
            }

            // Conversão AHT10 (datasheet) feita aqui, no Core 0
            reading.board_id      = payload.board_id;
            reading.temperature_c = aht10_raw_to_celsius(payload.temp_raw);
            reading.humidity_pct  = aht10_raw_to_rh_pct(payload.hum_raw);
            reading.adc_raw       = payload.adc_raw;
            reading.lumi_pct      = ldr_adc_to_pct(payload.adc_raw);   // 0 % = escuro, 100 % = luz máxima
            reading.rx_uptime_ms  = (uint32_t)(esp_timer_get_time() / 1000);
            reading.ts_ms         = time_sync_unix_ms();   // Unix ms (NTP) do instante da recepção; 0 se sem NTP

            // Não bloqueante: se a fila encher, descarta e conta (nunca trava o rádio)
            if (xQueueSend(q, &reading, 0) != pdTRUE) {
                fila_cheia++;
            }
        }

        if (zero_seen && (xTaskGetTickCount() - last_recover) >= pdMS_TO_TICKS(RECOVER_MIN_INTERVAL_MS)) {
            last_recover = xTaskGetTickCount();
            reinit++;
            ESP_LOGW(TAG, "Payload todo zero (MISO/VCC instavel) -> reinicializando nRF24 (#%lu)", (unsigned long)reinit);
            nrf_init_rx();
        }

        if ((xTaskGetTickCount() - last_status) >= pdMS_TO_TICKS(NRF_CHECK_PERIOD_MS)) {
            last_status = xTaskGetTickCount();
            if (!nrf_config_ok()) {
                reinit++;
                ESP_LOGW(TAG, "Chip perdeu configuração (CONFIG=0x%02X, CH=0x%02X) -> reinicializando (#%lu)",
                         nrf_read_reg(REG_CONFIG), nrf_read_reg(REG_RF_CH), (unsigned long)reinit);
                nrf_init_rx();
            } else if ((xTaskGetTickCount() - last_print) >= pdMS_TO_TICKS(NRF_STATUS_PRINT_MS)) {
                last_print = xTaskGetTickCount();
                LOGC_I(LOGC_MAGENTA, TAG, "[STATUS] rx=%lu | descartados=%lu | zeros=%lu | fila_cheia=%lu | reinit=%lu | chip OK",
                         (unsigned long)total, (unsigned long)descartados, (unsigned long)zeros,
                         (unsigned long)fila_cheia, (unsigned long)reinit);
            }
        }

        vTaskDelay(pdMS_TO_TICKS(5));
    }
}

// ================= MAIN =================
void app_main(void) {
    spi_bus_config_t bus_config = {
        .mosi_io_num = MOSI,
        .miso_io_num = MISO,
        .sclk_io_num = SCK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1
    };
    ESP_ERROR_CHECK(spi_bus_initialize(SPI2_HOST, &bus_config, SPI_DMA_DISABLED));

    spi_device_interface_config_t dev_config = {
        .mode = 0,
        .clock_speed_hz = 1000000,
        .spics_io_num = CSN,
        .queue_size = 1,
    };
    ESP_ERROR_CHECK(spi_bus_add_device(SPI2_HOST, &dev_config, &dev));

    nrf_init_rx();

        // Fila Core 0 -> Core 1 (único canal entre os núcleos)
    QueueHandle_t sensor_queue = xQueueCreate(SENSOR_QUEUE_LEN, sizeof(SensorReading_t));
    if (sensor_queue == NULL) {
        ESP_LOGE(TAG, "Falha ao criar a fila");
        return;
    }

    // Core 0: rádio (prioridade maior) | Core 1: consumidor/print
    xTaskCreatePinnedToCore(nrf_receive_task,  "nrf_rx",       4096, sensor_queue, 5, NULL, 0);
    xTaskCreatePinnedToCore(serial_print_task, "serial_print", 4096, sensor_queue, 3, NULL, 1);

    // Core 1: rede (Wi-Fi -> NTP -> MQTT). Sobe Wi-Fi/NTP/MQTT e se encerra; a conexão segue
    // viva nas tasks internas. Credenciais/broker: ver main/app_config.h
    xTaskCreatePinnedToCore(network_task, "network", 5120, NULL, 4, NULL, 1);
}