# Central ESP32 — nRF24 → MQTT → Fuzzy + ocupação → IR

Firmware da central (ESP-IDF 6.1, ESP32 clássico, flash de 2 MB). Recebe sensores por rádio nRF24 e os publica por MQTT; recebe o nível Fuzzy e a contagem de pessoas por MQTT, calcula um setpoint de temperatura e o envia por infravermelho (COOLIX) aos 2 Splits. Versão documentada: V17.

## Antes do 1º build
1. Edite **`main/app_config.h`** (único arquivo de configuração): `WIFI_SSID`, `WIFI_PASSWORD`, `MQTT_BROKER_HOST`, `MQTT_USERNAME`, `MQTT_PASSWORD`. Se o LED IR não estiver no GPIO 25, ajuste também `IR_GPIO`.
   - Enquanto os valores de exemplo (`SEU_WIFI_SSID`, `IP_DO_SERVIDOR`, `SENHA_DO_ENV`) permanecerem, o firmware se recusa a subir o Wi-Fi/MQTT e avisa no log.
   - Esse arquivo contém senhas: não publique em repositório público.
2. O 1º `idf.py build` precisa de **internet** (baixa `espressif/mqtt` e `espressif/cjson`, componentes gerenciados no IDF 6.x).
3. Se o `sdkconfig` antigo causar conflito: `idf.py fullclean` e rebuild.

## Arquitetura
```
STM32 (nós) --nRF24--> [Core 0] nrf_rx --fila(10)--> [Core 1] serial_print --MQTT--> Mosquitto --Telegraf--> InfluxDB
Servidor Fuzzy  --MQTT /server/level-----------------> fuzzy_receiver  \
Bridge ocupação --MQTT wsn/occupancy/contagem--------> occupancy_receiver --> control_task --> ir_policy --> ir_sender --> LED IR --> 2 Splits
                                                                            \--> MQTT wsn/central/setpoint_central
```

| Core | Task / módulo | Prio | Stack | Função |
|---|---|---|---|---|
| 0 | `nrf_receptor.c` (`nrf_rx`) | 5 | 4096 | Recebe nRF24, valida, converte, carimba `ts_ms` (NTP) e põe na fila |
| 1 | `serial_print_task.c` | 3 | 4096 | Lê a fila, imprime no terminal e publica via MQTT |
| 1 | `network_task.c` (`network`) | 4 | 5120 | Registra as assinaturas, cria a `control`, sobe Wi-Fi → NTP → MQTT e se encerra |
| 1 | `control_task.c` (`control`) | 3 | 6144 | Orientada a evento (acorda na chegada de Fuzzy/contagem; tick de segurança de 10 s): coleta → ΔL_ff → L_final → setpoint → política IR → banco |
| 1* | `ir/ir_service.c` (`IR`) | 3 | 4096 | Gera a onda e dispara o RMT (*core definido por `IR_CORE`, padrão 1) |
| 1 | `wifi_manager.c` | – | – | Wi-Fi STA + reconexão automática |
| 1 | `time_sync.c` | – | – | SNTP + `time_sync_unix_ms()` |
| 1 | `mqtt_publisher.c` | – | – | Cliente MQTT, publica em `wsn/central/sensores` e `wsn/central/setpoint_central` (QoS 1) |
| 1 | `occupancy_receiver.c` | – | – | Assina `wsn/occupancy/contagem`, valida, `people = max(0, entradas − saidas)`, expõe `occupancy_get_snapshot()` |
| 1 | `fuzzy_receiver.c` | – | – | Assina `/server/level`, valida (`ts_ms`, faixa de `level`) e guarda L_fuzzy |
| 1 | `ir_sender.c` | – | – | Adaptador: emite o setpoint `IR_SEND_COUNT` vezes pelo `IR_GPIO` (alimenta os 2 Splits; driver em `main/ir/`) |
| – | `ir_policy.c` | – | – | Política IR (histerese, guarda, passo, boot, turma), pura, sem IDF |
| – | `control_calc.c` | – | – | Fórmulas do controle (puras, sem IDF) |
| – | `occupancy_filter.c` | – | – | Mediana (N_med) e passa-baixas (N_lag), lógica pura sem IDF |
| – | `control_params.h` | – | – | **Todas as constantes de controle** (K_occ, τ_n, limites, T_min/T_max, validades, política IR) |
| – | `sensor_json.c` | – | – | Monta os JSON (sem dependência de IDF) |

`sdkconfig.defaults` pede Wi-Fi, LwIP e MQTT no Core 1 (o Core 0 fica livre para o rádio).

## Hardware e pinagem
- **nRF24L01** (`main/nrf_receptor.c`, SPI2): MOSI 23 · MISO 19 · SCK 18 · CE 16 · CSN 17. Canal 0x5A, 250 kbps, CRC de 8 bits, endereço E7E7E7E7E7, payload estático de 16 bytes.
- **LED IR:** `IR_GPIO` = **25** (definido em `main/app_config.h`; é a única fonte, o README e o código devem sempre concordar com esse valor). Um único sinal alimenta os 2 Splits, via transistor.
- Teste rápido do LED: aponte a câmera de um celular para ele durante um envio; deve aparecer um brilho roxo. O log de emissão aparece mesmo que o LED esteja em outro pino.

## Sensores (nRF24 → MQTT)
Payload: `{"node":1,"temp":25.30,"umid":60.10,"lumi":340,"ts_ms":1767225600000}`

- `lumi` = luminosidade em **%** (double, 0 = sem luz, 100 = luz máxima), convertida na central a partir da leitura bruta do ADC do LDR (0..4095) que o nó envia. Conversão linear com limite 0..100: `pct = (adc − LDR_ADC_DARK) / (LDR_ADC_BRIGHT − LDR_ADC_DARK) · 100`, em `sensor_types.h`. Padrão: `DARK=4095`, `BRIGHT=0` (ADC baixo = muita luz). Se o seu divisor for o contrário, troque os dois valores; calibre-os com as leituras reais do ambiente. Atenção: pontos antigos no banco guardam o valor bruto 0..4095 no mesmo campo `lumi`.
- Validações no rádio: `board_id` de 1 a 6, contagens AHT10 de 20 bits, faixas físicas (−40..85 °C, 0..100 %), ADC ≤ 4095 e padding zerado. Pacotes todos zero reinicializam o chip; a saúde dos registradores é conferida a cada 10 s e o `[STATUS]` é impresso a cada 20 s.
- O `ts_ms` é o instante da **recepção** na central, não da medição. Se o NTP ainda não sincronizou, a leitura não é publicada.
- Os dados dos nós **não são guardados** na central e **não participam da malha de controle**: vão direto ao banco.

## Ocupação (recepção e preparo do controle)
- Payload: `{"entradas":3,"saidas":1,"ts_ms":...,"lifetime":320}`. Só `entradas`, `saidas` e `ts_ms` são usados; o `lifetime` (s, do bridge) é **ignorado**.
- `entradas` e `saidas` precisam ser inteiros de 0 a 1 000 000. `people = max(0, entradas − saidas)`: resultado negativo vira 0.
- `ts_ms` do payload é a fonte da verdade: amostras com `ts_ms` repetido ou mais antigo que o da última aceita são ignoradas em silêncio; a validade é `agora (NTP) − ts_ms ≤ OCC_VALID_MS` (60 s).
- `N_med` (mediana das últimas `OCC_MEDIAN_WINDOW` = 5 amostras) atualiza a cada contagem recebida. `N_lag[k] = N_lag[k−1] + α·(N_med − N_lag[k−1])`, `α = 1 − e^(−dt/τ_n)`, **avança a cada passo da `control_task`** (`occupancy_lag_step(dt)`) pelo **tempo real decorrido**, independente de chegar mensagem. Na 1ª amostra, `N_lag = N_med`.
- Terminal: 1 linha `[OCC]` só quando `people` muda; descartes (JSON/ts_ms/amostra velha) são avisados no máx. 1x a cada 10 s.
- A task de controle lê o estado com `occupancy_get_snapshot()` (o campo `valid` indica se pode ser usado).

## Fuzzy
- Tópico `/server/level` (**o nome começa com barra**). Payload: `{"ts_ms":1731590400123,"level":40.33}`.
- Validação: JSON válido, `ts_ms` numérico em **milissegundos** (valores abaixo de nov/2023 são tratados como "enviado em segundos" e descartados), `level` entre 0 e 100, amostra não mais velha que `FUZZY_VALID_MS`. Amostra repetida ou mais antiga que a última aceita é ignorada em silêncio. Avisos de descarte: no máx. 1 a cada 10 s.

## Controle (Fuzzy + feed-forward)
```
ΔL_ff    = limitar(K_occ·(N_med − N_lag), ±30)
L_final  = limitar(L_fuzzy + ΔL_ff, 0, 100)
setpoint = arredondar(T_max − L_final/100·(T_max − T_min))      (T_max = 26, T_min = 20)
```
Cada °C equivale a 16,67 pontos de L. Fronteiras de arredondamento: 26→25 em L≈8,3; 25→24 em 25; 24→23 em 41,7; 23→22 em 58,3; 22→21 em 75; 21→20 em 91,7.

- Modos: `COMPLETO` (Fuzzy + ocupação válidos), `SEM_OCUP` (ΔL_ff = 0) e `DEGRADADO` (Fuzzy inválido → setpoint seguro 23 °C, **enviado por IR** aos Splits na hora, sem histerese, intervalo mínimo nem passo; se o 23 °C já é o aplicado, não reenvia).
- Terminal `[CTRL]`: o cálculo roda a cada dado novo e ao menos a cada 10 s, mas só é impresso (a) quando chega um **Fuzzy novo**, (b) na hora em que o modo ou o setpoint calculado mudam, e (c) a cada `CTRL_LOG_PERIOD_S` (30 s, tempo real) **só quando a malha pede atenção**: Fuzzy **atrasado** (idade ≥ período+latência+folga = 210 s, com aviso `faltam N s para o modo DEGRADADO`) ou já em DEGRADADO.
- Validade do Fuzzy: não é um temporizador iniciado no 1º Fuzzy. A idade é `agora (NTP) − ts_ms do último Fuzzy aceito`; cada Fuzzy válido novo renova o prazo. Passou de `FUZZY_VALID_MS` sem novo, vira DEGRADADO. `FUZZY_VALID_MS = (perdas+1)·período + latência + folga = 2·150 + 40 + 20 = 360 s`, calculado de `FUZZY_PERIOD_S`/`FUZZY_LATENCY_S`/`FUZZY_MARGIN_S`/`FUZZY_LOSS_TOLERATED` (tolera 1 Fuzzy perdido). A idade normal fica entre 40 e 190 s.
- Variáveis ficam em `control_state_t`; outras tasks leem com `control_get_state()`.

## IR (política)
- Cada temperatura é um quadro COOLIX de estado completo (COOLIX não tem bit de ligar: o quadro já liga o ar): modo COOL, TEMP e ventilador **MAX**, composto em `ir_request_temperature` a partir da tabela de temperaturas (macros `COOLIX_*` e `IR_COOLIX_MODE`/`IR_COOLIX_FAN` em `main/ir/IR_utils.h`). O ar nunca é desligado.
- Política em `control_params.h` (`IR_*`), decidida a cada ciclo, nesta ordem:
  1. Sem Fuzzy válido (DEGRADADO): envia `CTRL_SETPOINT_SAFE_C` (23 °C) de uma vez, sem histerese, intervalo nem passo; se já é o aplicado, não faz nada. Vale também no boot, antes do 1º Fuzzy.
  2. Estado desconhecido (boot, com Fuzzy válido): envia o setpoint calculado, sem histerese nem intervalo.
  3. Setpoint calculado igual ao aplicado: nada a fazer.
  4. `|L_final − L_aplicado| < 8` (`IR_HYST_POINTS`): dentro da histerese.
  5. Intervalo mínimo desde o último quadro: `IR_MIN_INTERVAL_S` = 150 s (igual ao período do Fuzzy); **60 s na entrada de turma** (ΔL_ff ≥ 15, `IR_TURMA_DL_FF`). Não vale para o 1º quadro depois de um setpoint seguro (o Fuzzy voltou): esse sai sem esperar o intervalo, mas ainda respeita histerese e passo.
  6. Passo máximo de 1 °C (`IR_MAX_STEP_C`), **exceto salto direto**: se `|alvo − aplicado| > IR_JUMP_DIRECT_C` (2 °C), o alvo é enviado de uma vez (20→26 = 1 envio; 20→22 = passos de 1 °C). `IR_TURMA_RELAX_STEP` (0, em aberto) permitiria ignorar o passo máximo na entrada de turma.
- Sem reenvio periódico: o envio é orientado a evento e sem ACK. Se o ar for alterado pelo controle remoto ou perder o quadro, a central só corrige quando o setpoint mudar.
- Se um passo é limitado, L_aplicado = L equivalente ao setpoint enviado (evita travar a histerese).
- **Quadros no ar:** cada setpoint é emitido `IR_SEND_COUNT` (2) vezes, com `IR_SEND_GAP_MS` (200 ms) entre elas, e cada emissão contém 2 quadros COOLIX idênticos (como o controle original). Ou seja, **4 quadros por setpoint**, em cerca de 0,8 s. A `control_task` fica parada 200 ms durante o envio.
- Terminal `[IR]`: 1 linha por quadro enviado (na hora; em DEGRADADO com `motivo=modo degradado (setpoint seguro)`) e, junto com as linhas `[CTRL]` (mesmas regras acima), 1 linha explicando por que **não** enviou (`setpoint calculado X == aplicado X`, histerese, aguardando intervalo, setpoint seguro já aplicado). Alvo novo aguardando intervalo avisa na hora. O driver também imprime, por emissão, o código exato: `IR COOLIX 0x... emitido (modo=… vent.=… temp_cod=…)`.

## Driver IR (`main/ir/`)
- Fluxo: `ir_request_temperature` monta o código → task `IR` gera a onda (`ir_wave`) → backend RMT emite com portadora de 38 kHz, duty 1/3 e resolução de 1 µs.
- Quadro COOLIX: 24 bits (B2 | byte do meio | byte baixo), cada byte seguido do seu inverso. Layout: bits 15–13 ventilador (1 = máx., 2 = médio, 4 = baixo, 5 = automático); bits 12–8 = 0x1F (sensor ignorado); bits 7–4 temperatura; bits 3–2 modo (0 = COOL).
- Validado contra o controle original da sala: o ventilador ALTO do controle é `0xB23F50`, exatamente o que a central monta para 23 °C.
- Buffer: uma emissão (2 quadros) usa 203 das 510 meias-ondas disponíveis e dura cerca de 289 ms.
- Segurança: falha de RMT ou timeout (3 s) bloqueia novos envios até reiniciar; fila de 8 pedidos; se o driver recusar a 1ª emissão, a política tenta de novo no ciclo seguinte.
- Código sem uso no driver: caminho Hitachi (`ir_send_hitachi_ac`, `ir_request_hitachi`) e constantes `LIGARAC23_COOLIX`, `DESLIGARAC_COOLIX`, `MUDARDIRECAO_COOLIX`.

## Setpoint no banco (`wsn/central/setpoint_central`)
- Publica o setpoint **efetivamente acionado pelo IR** (`ir_applied_c`), nunca o calculado. Se o IR acionou um quadro, vai o valor novo (já com o passo limitado de 1 °C); se o calculado mudou mas o IR **não** acionou (guarda, histerese, driver falhou), vai o valor anterior, que é o que continua no Split.
- Gatilhos: (a) **IR acionou um quadro**; (b) **chegou um Fuzzy novo**, variando o setpoint ou não; (c) **a cada `DB_PUBLISH_PERIOD_S` (20 s)** desde o último envio ao banco (qualquer motivo).
- Enquanto nenhum quadro foi acionado (IR desabilitado ou driver sem aceitar o 1º quadro) não há nada a publicar. Em DEGRADADO o valor publicado passa a ser o setpoint seguro, assim que o IR o envia.
- Payload: `{"setpoint":21,"ts_ms":1767225600000}` (Unix ms, NTP). QoS 1, sem retain. Telegraf grava no bucket `wsn`, medição `setpoint_central`, campo `setpoint` (float).
- Terminal: `[MQTT] [BANCO] setpoint aplicado pelo IR #N enviado (IR acionado|Fuzzy novo|periodico; calculado=X C): {...}`; se falhar (broker desconectado, sem NTP): aviso (no máx. 1 a cada 30 s) e nova tentativa no próximo tick (10 s).
- Demais telemetria da malha (L_final, ΔL_ff, N_med/N_lag, modo): ainda não implementada.

## Temporização e sincronização
- **Acorda por evento:** `fuzzy_receiver` e `occupancy_receiver` chamam `control_task_notify()` ao aceitar uma amostra nova; a malha roda ~200 ms depois (`CTRL_EVENT_COALESCE_MS` junta Fuzzy + contagem quase simultâneos).
- **Tick de segurança:** `CTRL_PERIOD_S` = 10 s garante o avanço do N_lag, a guarda IR e a nova tentativa quando nada chega. A task também acorda exatamente no instante do próximo envio periódico ao banco (`DB_PUBLISH_PERIOD_S`), então o "20 em 20 s" não deriva com o tick.
- **Fonte única das validades:** `FUZZY_PERIOD_S`, `FUZZY_LATENCY_S`, `FUZZY_MARGIN_S`, `FUZZY_LOSS_TOLERATED` em `control_params.h`; validade e janela de aviso derivam deles.
- **Diagnóstico `[SYNC]`:** a cada Fuzzy novo imprime a idade na chegada e o intervalo desde o anterior. Latência constante alta sugere relógio do servidor fora de sincronia ou tempo de processamento do Fuzzy (a idade usa NTP da ESP − `ts_ms` do servidor); ajuste os parâmetros ao que o log mostrar.
- **NTP:** `pool.ntp.org`, ressincroniza a cada 1 h. A central espera até 20 s pelo 1º sincronismo e segue mesmo sem ele; até sincronizar, nada é publicado e o Fuzzy/ocupação são considerados inválidos.
- **MQTT com sessão persistente** (`MQTT_PERSISTENT_SESSION 1`): mensagens QoS 1 publicadas durante uma queda são entregues na reconexão (as vencidas são descartadas pelo `ts_ms`). Com broker Mosquitto, vale conferir `persistence true` e `max_queued_messages`. Keep-alive de 30 s, reconexão a cada 5 s, assinaturas refeitas a cada conexão.
- **Limites do cliente MQTT:** até 4 assinaturas (usa 2), mensagem recebida de no máximo 255 bytes, JSON de saída de até 127 bytes.

## Parâmetros principais (`control_params.h`)
| Parâmetro | Valor | Observação |
|---|---|---|
| `CTRL_K_OCC` | 1,2 pontos/pessoa | provisório |
| `OCC_TAU_N_S` | 900 s | provisório |
| `CTRL_DL_FF_LIMIT` | 25 pontos | provisório |
| `OCC_MEDIAN_WINDOW` | 5 amostras | provisório; máx. 15 |
| `OCC_VALID_MS` | 60 000 ms | provisório; deve ser maior que o intervalo máximo entre publicações do bridge, senão o modo alterna COMPLETO/SEM_OCUP |
| `FUZZY_PERIOD_S` / `LATENCY_S` / `MARGIN_S` | 150 / 40 / 20 s | validade derivada: 360 s |
| `CTRL_T_MIN_C` / `T_MAX_C` / `SETPOINT_SAFE_C` | 20 / 26 / 23 °C | provisório |
| `IR_HYST_POINTS` | 8,0 | cerca de meio °C |
| `IR_MIN_INTERVAL_S` | 150 s | turma: 60 s (`IR_TURMA_MIN_INTERVAL_S`) |
| `IR_MAX_STEP_C` / `IR_JUMP_DIRECT_C` | 1 / 2 °C | salto direto acima de 2 °C |
| `IR_TURMA_DL_FF` | 15 pontos | provisório |
| `IR_SEND_COUNT` / `IR_SEND_GAP_MS` | 2 / 200 ms | emissões por setpoint |
| `DB_PUBLISH_PERIOD_S` | 20 s | publicação periódica ao banco |
| `CTRL_PERIOD_S` / `CTRL_EVENT_COALESCE_MS` | 10 s / 200 ms | tick de segurança / junção de rajadas |

## Cores do terminal (`main/log_colors.h`)
| Cor | Significado |
|---|---|
| Vermelho / Amarelo | erro / aviso (padrão `ESP_LOGE` / `ESP_LOGW`) |
| Verde | demais sucessos (boot, Wi-Fi, NTP...) |
| Magenta | sucesso do rádio nRF24 (leitura recebida, `[STATUS]`, chip pronto) |
| Ciano | sucesso do MQTT (conexão, assinatura, envio de leitura, envio do setpoint ao banco, contagem recebida) |
| Branco | cálculos da malha (`[CTRL]`, `[SYNC]`, decisões `Sem envio` / `pendente` da política IR) |
| Azul | envio do IR (`Quadro enviado`, `IR COOLIX ... emitido`) |

As cores são códigos ANSI na própria mensagem (macro `LOGC_I`); funcionam em terminais que interpretam ANSI (`idf.py monitor`, terminal do VS Code).

## Build e configuração
- ESP-IDF 6.1.0, alvo `esp32`, flash de 2 MB, CPU a 160 MHz. Dependências: `espressif/mqtt` 1.1.0 e `espressif/cjson` 1.7.19~2.
- `partitions.csv`: NVS, PHY e uma única partição `factory` de 1,9 MB (a padrão de 1 MB não comporta Wi-Fi + MQTT). **Não há OTA**: a atualização é por USB.
- Build em `-Og` com asserções ativas (perfil de depuração). Brownout ativo. Task watchdog de 5 s **sem pânico** (só registra no log, não reinicia); interrupt watchdog de 300 ms.
- O cliente MQTT usa TCP puro (porta 1883), sem TLS, apesar de o suporte a SSL estar habilitado no SDK.

## Limitações conhecidas
- IR de mão única, sem ACK e sem reenvio periódico (ver seção IR).
- Um `ts_ms` do Fuzzy ou da ocupação à frente do relógio da ESP nunca envelhece e bloqueia as amostras seguintes (que seriam "mais velhas") até o relógio alcançar aquele valor.
- Credenciais e MQTT em texto no código, sem TLS.
- Sem OTA; sem telemetria da malha além do setpoint aplicado.