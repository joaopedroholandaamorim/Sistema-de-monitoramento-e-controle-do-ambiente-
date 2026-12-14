# Guia definitivo: Mosquitto + Telegraf → InfluxDB

## Passo 1: Tópicos MQTT (referência)

| Tópico | Publica | Assina | Payload |
| --- | --- | --- | --- |
| `wsn/central/sensores` | ESP32 DevKit | Telegraf | `{"node":1,"temp":25.3,"umid":60.1,"lumi":340,"ts_ms":1767225600000}` |
| `wsn/central/setpoint_central` | ESP32 DevKit (central) | Telegraf | `{"setpoint":20,"ts_ms":1767225600000}` |
| `wsn/occupancy/camera` | ESP32-CAM | Telegraf | `{"entradas":3,"saidas":1,"ts_ms":1795887871406}` |
| `/server/level` | Servidor fuzzy (grupo 4) | ESP32 DevKit | `{"ts_ms":1731590400123,"level":40.33}` |
| `wsn/occupancy/contagem` | Bridge Python (occupancy\_bridge) | ESP32 DevKit e ESP32-CAM | `{"entradas":3,"saidas":1,"ts_ms":1767225600000,"lifetime":320}` |

Todos os timestamps se chamam `ts_ms` (Unix em ms, NTP). O tópico `/server/level` começa com barra, e isso faz diferença no MQTT.

O `lifetime` existe só em `wsn/occupancy/contagem`: o bridge Python (passo 10) o calcula como a idade do dado no Influx, em segundos. A ESP32-CAM não envia `lifetime`.

## Passo 2: Criar os buckets no InfluxDB

```bash
docker exec <container_influx> influx bucket create -n wsn -o <ORG>
docker exec <container_influx> influx bucket create -n occupancy -o <ORG>
```

## Passo 3: Criar os tokens no InfluxDB

Na UI, vá em **API Tokens → Custom API Token** e crie dois tokens:

- **Token do Telegraf:** Write em `wsn` e `occupancy`.
- **Token dos scripts Python:** Read em `wsn` e `occupancy`. Vai no .env como INFLUX\_READ\_TOKEN e é usado pelo bridge Python (passo 10). Entregue também ao grupo 4.

## Passo 4: Descobrir a rede do compose do Influx

```bash
docker network ls
docker inspect <container_influx> --format '{{json .NetworkSettings.Networks}}'
```

Anote o nome da rede (neste deploy: `aws_deploy_default`) e o nome do container do Influx (neste deploy: tcc\_influxdb).

## Passo 5: Criar a estrutura de pastas

```bash
mkdir -p mqtt-stack/mosquitto/config mqtt-stack/telegraf mqtt-stack/occupancy_bridge && cd mqtt-stack
```

```text
mqtt-stack/
├── docker-compose.yml
├── .env
├── mosquitto/config/mosquitto.conf
├── mosquitto/config/passwd        (gerado no passo 7)
├── telegraf/telegraf.conf
└── occupancy_bridge/              (passo 10)
    ├── Dockerfile
    ├── requirements.txt
    ├── config.py
    ├── influx_reader.py
    ├── mqtt_publisher.py
    └── main.py
```

## Passo 6: Criar o .env

```bash
INFLUX_TOKEN=token_de_escrita_do_telegraf
INFLUX_READ_TOKEN=token_de_leitura_do_bridge
INFLUX_ORG=sua_org
MQTT_USER=USUARIO_MQTT
MQTT_PASS=SENHA_MQTT

# Só valem se o bridge rodar fora do Docker (no compose são sobrescritos)
INFLUX_URL=http://localhost:8086
MQTT_HOST=IP_DO_SERVIDOR
```

## Passo 7: Configurar o Mosquitto com autenticação

`mosquitto/config/mosquitto.conf`:

```conf
listener 1883
allow_anonymous false
password_file /mosquitto/config/passwd
persistence true
persistence_location /mosquitto/data/
```

**Gerar o arquivo de senha** (use a mesma senha do `.env`):

```bash
docker run --rm -it -v $(pwd)/mosquitto/config:/mosquitto/config eclipse-mosquitto:2 \
  mosquitto_passwd -c /mosquitto/config/passwd adm_mqtt
sudo chown 1883:1883 mosquitto/config/passwd
chmod 0700 mosquitto/config/passwd
```

## Passo 8: Criar o docker-compose.yml

```yaml
services:
  mosquitto:
    image: eclipse-mosquitto:2
    container_name: mosquitto
    restart: unless-stopped
    ports:
      - "1883:1883"
    volumes:
      - ./mosquitto/config/mosquitto.conf:/mosquitto/config/mosquitto.conf
      - ./mosquitto/config/passwd:/mosquitto/config/passwd
      - mosquitto_data:/mosquitto/data
    networks:
      - influx_net

  telegraf:
    image: telegraf:latest
    container_name: telegraf
    restart: unless-stopped
    depends_on:
      - mosquitto
    env_file: .env
    volumes:
      - ./telegraf/telegraf.conf:/etc/telegraf/telegraf.conf:ro
    networks:
      - influx_net

  occupancy_bridge:
    build: ./occupancy_bridge
    container_name: occupancy_bridge
    restart: unless-stopped
    depends_on:
      - mosquitto
    env_file: .env                           # traz INFLUX_ORG, INFLUX_READ_TOKEN, MQTT_USER, MQTT_PASS
    environment:
      INFLUX_URL: http://tcc_influxdb:8086   # <- nome do container do Influx
      MQTT_HOST: mosquitto
    networks:
      - influx_net

volumes:
  mosquitto_data:

networks:
  influx_net:
    external: true
    name: IP_DA_REDE   # <- nome da rede do passo 4
```

## Passo 9: Criar o telegraf/telegraf.conf

Troque `http://influxdb:8086` pelo nome do serviço/container do Influx (passo 4).

```
[agent]
  interval = "10s"
  flush_interval = "5s"
  omit_hostname = true

# ---------- Entrada: sensores (ESP32 DevKit) ----------
[[inputs.mqtt_consumer]]
  servers = ["tcp://mosquitto:1883"]
  username = "${MQTT_USER}"
  password = "${MQTT_PASS}"
  topics = ["wsn/central/sensores"]
  name_override = "sensores"
  client_id = "telegraf_sensores"
  data_format = "json_v2"

  [[inputs.mqtt_consumer.json_v2]]
    timestamp_path = "ts_ms"
    timestamp_format = "unix_ms"

    [[inputs.mqtt_consumer.json_v2.tag]]
      path = "node"

    [[inputs.mqtt_consumer.json_v2.field]]
      path = "temp"
      type = "float"

    [[inputs.mqtt_consumer.json_v2.field]]
      path = "umid"
      type = "float"

    [[inputs.mqtt_consumer.json_v2.field]]
      path = "lumi"
      type = "double"

# ---------- Entrada: setpoint (ESP32 DevKit central) ----------
[[inputs.mqtt_consumer]]
  servers = ["tcp://mosquitto:1883"]
  username = "${MQTT_USER}"
  password = "${MQTT_PASS}"
  topics = ["wsn/central/setpoint_central"]
  name_override = "setpoint_central"
  client_id = "telegraf_setpoint"
  data_format = "json_v2"

  [[inputs.mqtt_consumer.json_v2]]
    timestamp_path = "ts_ms"
    timestamp_format = "unix_ms"

    [[inputs.mqtt_consumer.json_v2.field]]
      path = "setpoint"
      type = "float"

# ---------- Entrada: ocupação (ESP32-CAM) ----------
[[inputs.mqtt_consumer]]
  servers = ["tcp://mosquitto:1883"]
  username = "${MQTT_USER}"
  password = "${MQTT_PASS}"
  topics = ["wsn/occupancy/camera"]
  name_override = "ocupacao"
  client_id = "telegraf_occupancy"
  data_format = "json_v2"

  [[inputs.mqtt_consumer.json_v2]]
    timestamp_path = "ts_ms"
    timestamp_format = "unix_ms"

    [[inputs.mqtt_consumer.json_v2.field]]
      path = "entradas"
      type = "int"

    [[inputs.mqtt_consumer.json_v2.field]]
      path = "saidas"
      type = "int"

# ---------- Saídas ----------
[[outputs.influxdb_v2]]
  urls = ["http://influxdb:8086"]
  token = "${INFLUX_TOKEN}"
  organization = "${INFLUX_ORG}"
  bucket = "wsn"
  namepass = ["sensores", "setpoint_central"]

[[outputs.influxdb_v2]]
  urls = ["http://influxdb:8086"]
  token = "${INFLUX_TOKEN}"
  organization = "${INFLUX_ORG}"
  bucket = "occupancy"
  namepass = ["ocupacao"]
```

O `node` fica gravado como tag de texto no Influx (`"1"`). Nas queries, filtre com `r.node == "1"`.

O `setpoint` é gravado como `float`, mesmo que o payload mande um inteiro (ex.: `20`). Assim o Influx não rejeita escritas futuras com valores decimais (ex.: `20.5`), já que o tipo de um campo não pode mudar depois da primeira escrita. A medição no bucket `wsn` se chama `setpoint_central`.

## Passo 10: Bridge Python (occupancy\_bridge)

O bridge lê a contagem mais recente do bucket `occupancy` e a publica em `wsn/occupancy/contagem` com o campo extra `lifetime` (idade do dado, em segundos). A ESP32 DevKit e a ESP32-CAM assinam esse tópico.

1. A cada 2 s ele consulta o último ponto `ocupacao` (`entradas`, `saidas`) no Influx, com o token de leitura.
2. Publica `{"entradas":3,"saidas":1,"ts_ms":...,"lifetime":320}` com QoS 1 e retain, quando há dado novo e a cada 30 s como heartbeat. O `ts_ms` é sempre o instante do envio, porque a central ignora `ts_ms` repetido.
3. Se não houver dado, ou se o último ponto tiver mais de 9000 s (2 h 30), envia `entradas=0`, `saidas=0` e `lifetime=0`.
4. Das 20h às 6h (America/Fortaleza) não consulta o Influx nem publica.

O código fica na pasta `occupancy_bridge/`:

```text
occupancy_bridge/
├── Dockerfile
├── requirements.txt    influxdb-client, paho-mqtt, python-dotenv
├── config.py           configurações (cada uma pode ser sobrescrita por variável de ambiente)
├── influx_reader.py    lê o último ponto do bucket occupancy
├── mqtt_publisher.py   publica no tópico de contagem
└── main.py             laço principal: silêncio noturno, heartbeat e dado antigo
```

`Dockerfile`:

```dockerfile
FROM python:3.12-slim
WORKDIR /app
COPY requirements.txt .
RUN pip install --no-cache-dir -r requirements.txt
COPY *.py .
CMD ["python", "-u", "main.py"]
```

Principais variáveis (valores padrão do `config.py`; mude no `.env` ou no `environment` do compose):

| Variável | Padrão | Função |
| --- | --- | --- |
| `INFLUX_URL` | `http://localhost:8086` | Endereço do Influx (no compose: `http://IP:8086`) |
| `INFLUX_READ_TOKEN` | — | Token de leitura do passo 3 |
| `MQTT_HOST` | `localhost` | Broker (no compose: `mosquitto`) |
| `POLL_INTERVAL_S` | `2` | Intervalo de consulta ao Influx, em s |
| `HEARTBEAT_INTERVAL_S` | `30` | Republica mesmo sem mudança; manter entre 20 e 30 s |
| `MAX_DATA_AGE_S` | `9000` | Idade máxima do dado antes de enviar zeros, em s |
| `SLEEP_START_HOUR` / `SLEEP_END_HOUR` | `20` / `6` | Janela de silêncio, em horas |
| `TIMEZONE` | `America/Fortaleza` | Fuso usado na janela de silêncio |

## Passo 11: Subir a stack

```bash
docker compose up -d --build
docker logs -f telegraf
docker logs -f occupancy_bridge
```

Nos logs não deve aparecer erro de conexão, 401 ou 404. No bridge, a linha "Conectado ao broker" confirma o login no Mosquitto.

Se a stack já estava rodando, basta reiniciar o Telegraf para ele carregar o novo tópico:

```bash
docker compose restart telegraf
```

## Passo 12: Testar

Publicar dados de teste:

```bash
docker exec mosquitto mosquitto_pub -u adm_mqtt -P sua_senha -t wsn/central/sensores \
  -m '{"node":1,"temp":25.3,"umid":60.1,"lumi":340,"ts_ms":1767225600000}'

docker exec mosquitto mosquitto_pub -u adm_mqtt -P sua_senha -t wsn/central/setpoint_central \
  -m '{"setpoint":20,"ts_ms":1767225600000}'

docker exec mosquitto mosquitto_pub -u adm_mqtt -P sua_senha -t wsn/occupancy/camera \
  -m '{"entradas":3,"saidas":1,"ts_ms":1767225600000}'
```

Conferir no Influx:

```bash
docker exec <container_influx> influx query 'from(bucket:"wsn") |> range(start:-10y)' -o <ORG>
docker exec <container_influx> influx query 'from(bucket:"occupancy") |> range(start:-10y)' -o <ORG>
```

Para conferir só o setpoint:

```bash
docker exec <container_influx> influx query \
  'from(bucket:"wsn") |> range(start:-10y) |> filter(fn:(r) => r._measurement == "setpoint_central")' -o <ORG>
```

Para ver o que o bridge publica (com `lifetime`):

```bash
docker exec mosquitto mosquitto_sub -u adm_mqtt -P sua_senha -t wsn/occupancy/contagem -v
```

Das 20h às 6h (America/Fortaleza) o bridge fica em silêncio e não publica nada.

Testar o tópico do fuzzy (assine em um terminal e publique em outro):

```bash
docker exec mosquitto mosquitto_sub -u adm_mqtt -P sua_senha -t /server/level -v
docker exec mosquitto mosquitto_pub -u adm_mqtt -P sua_senha -t /server/level \
  -m '{"ts_ms":1731590400123,"level":40.33}'
```

Apagar os dados de teste depois (o delete do bucket `wsn` também remove o setpoint de teste):

```bash
docker exec <container_influx> influx delete -o <ORG> -b wsn \
  --start 2025-12-31T00:00:00Z --stop 2026-01-02T00:00:00Z
docker exec <container_influx> influx delete -o <ORG> -b occupancy \
  --start 2025-12-31T00:00:00Z --stop 2026-01-02T00:00:00Z
```

Se você já testou com os nomes antigos de campos (`temperatura`, `umidade`, `luminosidade`, `luminos`, `timestamp`), rode esses deletes antes de testar de novo.

## Passo 13: Liberar a porta e repassar os dados à equipe

Libere a porta **1883** no firewall do servidor.

Repasse a todos os módulos e ao grupo 4:

- **Broker:** `IP_DO_SERVIDOR:1883`
- **Usuário/senha MQTT:** `USUARIO_MQTT` / a senha definida
- **Token de leitura do Influx:** só para o grupo 4 e para o seu script Python
- **Tópicos e payloads:** conforme a tabela do passo 1
