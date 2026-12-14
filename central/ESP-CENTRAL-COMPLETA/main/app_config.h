#pragma once
/* =====================================================================================
 *  app_config.h  --  CONFIGURAÇÕES DO USUÁRIO (Wi-Fi, NTP, MQTT / InfluxDB)
 * =====================================================================================
 *  >>> ESTE É O ÚNICO ARQUIVO QUE VOCÊ PRECISA EDITAR PARA CONECTAR AO SERVIDOR. <<<
 *
 *  Fluxo dos dados (Core 1):
 *    ESP32 --Wi-Fi--> Broker Mosquitto --> Telegraf (assina o tópico) --> InfluxDB
 *                                                     (bucket "wsn")
 *
 *  ATENÇÃO: este arquivo contém a senha do broker. Não publique em repositório público.
 * ===================================================================================== */

/* -------------------------------------------------------------------------------------
 * 1) WI-FI  (a rede precisa alcançar o IP do servidor/broker)
 * ------------------------------------------------------------------------------------- */
#define WIFI_SSID          "NOME_REDE"        /* <<< ATUALIZAR: nome da rede Wi-Fi 2.4 GHz */
#define WIFI_PASSWORD      "SENHA_REDE"       /* <<< ATUALIZAR: senha ("" se a rede for aberta) */

/* -------------------------------------------------------------------------------------
 * 2) BROKER MQTT (Mosquitto)  -- valores do arquivo Guia_mqtt-esp32-central.md
 * ------------------------------------------------------------------------------------- */
#define MQTT_BROKER_HOST   "IP_MAQUINA_MQTT"       /* <<< ATUALIZAR: IP (ou hostname) da máquina do Mosquitto */
#define MQTT_BROKER_PORT   1883                   /*     listener 1883 (sem TLS)                            */
#define MQTT_USERNAME      "USUÁRIO_MQTT"                  /*     usuário definido no passwd do Mosquitto            */
#define MQTT_PASSWORD      "SENHA_MQTT"         /* <<< ATUALIZAR: senha do usuário "wsn" (.env / passwd)  */

/* Cada cliente conectado ao broker precisa de um ID ÚNICO (outro cliente com o mesmo ID
 * derruba esta conexão). Se tiver mais de uma central, mude este valor em cada uma. */
#define MQTT_CLIENT_ID     "wsn-central-esp32"

#define MQTT_PERSISTENT_SESSION    1              /* 1 = sessão persistente: o broker guarda as mensagens QoS 1 (Fuzzy/contagem) publicadas
                                                         durante uma queda e as entrega na reconexão (os receptores descartam as vencidas
                                                         pelo ts_ms). 0 = sessão limpa (mensagens da queda se perdem).               */
#define MQTT_KEEPALIVE_S           30             /* keep-alive do MQTT (segundos)           */
#define MQTT_RECONNECT_TIMEOUT_MS  5000           /* espera entre tentativas de reconexão    */

/* -------------------------------------------------------------------------------------
 * 3) TÓPICO DE PUBLICAÇÃO  (assinado pelo Telegraf -> grava no bucket WSN_central)
 *    Não altere sem combinar com quem mantém o Telegraf.
 * ------------------------------------------------------------------------------------- */
#define MQTT_TOPIC_SENSORES  "wsn/central/sensores"
#define MQTT_QOS_SENSORES    1                    /* 1 = entrega garantida (ao menos uma vez) */
#define MQTT_RETAIN_SENSORES 0                    /* telemetria NÃO deve ser retida           */

/* -------------------------------------------------------------------------------------
 * 3.0) TÓPICO DE PUBLICAÇÃO: setpoint enviado ao IR (Telegraf -> bucket wsn, medição "setpoint_central")
 *      Payload: {"setpoint":20,"ts_ms":1767225600000}
 *      Só é publicado quando um quadro IR é realmente emitido (nunca a cada cálculo).
 * ------------------------------------------------------------------------------------- */
#define MQTT_TOPIC_SETPOINT   "wsn/central/setpoint_central"
#define MQTT_QOS_SETPOINT     1                   /* entrega garantida (ao menos uma vez) */
#define MQTT_RETAIN_SETPOINT  0                   /* não reter                            */

/* -------------------------------------------------------------------------------------
 * 3.1) TÓPICO DE ASSINATURA: contagem de pessoas (publicada pelo Script Python)
 *      Payload: {"entradas":3,"saidas":1,"ts_ms":1795887871406,"lifetime":320}
 *      ("lifetime" = segundos, vem do bridge; a central o IGNORA, usa só entradas/saidas/ts_ms)
 *      (assinatura refeita automaticamente a cada reconexão com o broker)
 * ------------------------------------------------------------------------------------- */
#define MQTT_TOPIC_OCCUPANCY "wsn/occupancy/contagem"
#define MQTT_QOS_OCCUPANCY   1

/* -------------------------------------------------------------------------------------
 * 3.2) TÓPICO DE ASSINATURA: resultado do Fuzzy (centroide) -- Servidor Fuzzy (Grupo 4)
 *      Payload: {"ts_ms":1731590400123,"level":40.33}
 *      ATENÇÃO: o nome COMEÇA com barra ("/server/level"); sem ela o roteamento falha.
 * ------------------------------------------------------------------------------------- */
#define MQTT_TOPIC_FUZZY_LEVEL "/server/level"
#define MQTT_QOS_FUZZY_LEVEL   1

/* -------------------------------------------------------------------------------------
 * 3.3) EMISSOR IR (LED IR -> Splits). Parâmetros de política (histerese, guardas, passo,
 *      salto direto) ficam em control_params.h.
 * ------------------------------------------------------------------------------------- */
#define IR_GPIO   25      /* <<< ATUALIZAR se o LED IR estiver em outro pino (saída p/ transistor). Um único sinal
                             alimenta os 2 Splits; cada setpoint é emitido IR_SEND_COUNT vezes (control_params.h). */
#define IR_CORE   1       /* core da task do driver IR (1 = junto da malha de controle)           */

/* -------------------------------------------------------------------------------------
 * 4) NTP  (o guia exige ts_ms em Unix ms; sem NTP os dados cairiam em 1970)
 * ------------------------------------------------------------------------------------- */
#define NTP_SERVER         "pool.ntp.org"         /* pode trocar por "a.st1.ntp.br" (NTP.br) etc. */
#define NTP_SYNC_WAIT_MS   20000                  /* quanto esperar a 1ª sincronização (só p/ log) */
