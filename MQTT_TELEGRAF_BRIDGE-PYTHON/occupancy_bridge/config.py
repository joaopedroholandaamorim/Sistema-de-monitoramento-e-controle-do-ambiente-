"""
Configuração central. Tudo que muda entre máquinas/ambientes está aqui.
Cada valor pode ser sobrescrito por variável de ambiente (.env ou compose),
então normalmente você só altera o .env e não este arquivo.
"""
import os
from dotenv import load_dotenv

load_dotenv()


def _bool(name: str, default: bool) -> bool:
    return os.getenv(name, str(default)).strip().lower() in ("1", "true", "yes", "sim")


# ============================ INFLUXDB ============================
# Rodando FORA do Docker (direto no host do servidor): http://localhost:8086
# (a porta 8086 do container já está publicada).
# Rodando DENTRO do Docker (mesma rede do Influx): http://<nome_do_container_influx>:8086
# ex.: http://tcc_influxdb:8086  -> confira com `docker ps`.
INFLUX_URL = os.getenv("INFLUX_URL", "http://localhost:8086")

# Token de LEITURA (guia, passo 3: "Token dos scripts Python").
# Nome diferente de INFLUX_TOKEN de propósito: esse já existe no .env da stack
# e é o token de ESCRITA do Telegraf.
INFLUX_READ_TOKEN = os.getenv("INFLUX_READ_TOKEN", "")

INFLUX_ORG = os.getenv("INFLUX_ORG", "minha_org")          # mesma org do guia
INFLUX_BUCKET = os.getenv("INFLUX_BUCKET", "occupancy")  # bucket da câmera

# Measurement gravado pelo Telegraf (telegraf.conf: name_override = "ocupacao")
INFLUX_MEASUREMENT = os.getenv("INFLUX_MEASUREMENT", "ocupacao")

# Nomes dos fields (telegraf.conf: paths "entradas" e "saidas")
FIELD_ENTRADAS = "entradas"
FIELD_SAIDAS = "saidas"

# Janela de busca do último ponto. Se a câmera ficar mais tempo que isso
# sem escrever, o serviço não encontra nada e não publica.
INFLUX_LOOKBACK = os.getenv("INFLUX_LOOKBACK", "24h")

# ============================== MQTT ==============================
# Fora do Docker: IP/localhost do servidor. Dentro da rede da stack: "mosquitto".
MQTT_HOST = os.getenv("MQTT_HOST", "localhost")
MQTT_PORT = int(os.getenv("MQTT_PORT", "1883"))
MQTT_USER = os.getenv("MQTT_USER", "USUARIO_MQTT")          # mesmo do .env da stack
MQTT_PASS = os.getenv("MQTT_PASS", "SENHA_MQTT")             # mesma senha do .env da stack
MQTT_CLIENT_ID = os.getenv("MQTT_CLIENT_ID", "occupancy_bridge")

# Tópico do guia (passo 1). Quem assina: ESP32 DevKit e ESP32-CAM.
MQTT_TOPIC = os.getenv("MQTT_TOPIC", "wsn/occupancy/contagem")
MQTT_QOS = int(os.getenv("MQTT_QOS", "1"))

# RETAIN=True: o broker guarda a última contagem e entrega na hora a quem
# assinar depois (ex.: CAM ou central que reiniciaram). Ideal p/ recuperação.
MQTT_RETAIN = _bool("MQTT_RETAIN", True)

# ============================ TEMPORIZAÇÃO ========================
# De quanto em quanto tempo o serviço consulta o Influx para detectar
# atualização. A publicação em si só ocorre quando há dado novo.
# Latência total ≈ flush do Telegraf (até 5 s) + este intervalo.
POLL_INTERVAL_S = float(os.getenv("POLL_INTERVAL_S", "2"))

# True: ao subir, publica o último valor existente (recupera o estado).
# False: espera a primeira atualização nova.
PUBLISH_ON_START = _bool("PUBLISH_ON_START", True)

# Intervalo do "heartbeat": a ponte republica a contagem atual a cada N segundos
# MESMO SEM MUDANÇA, sempre com ts_ms novo (a central ignora ts_ms repetido).
# Assim, se este script morrer, a central percebe a falta de mensagens em 60 s.
# >>> Mantenha entre 20 e 30 s (precisa ficar bem abaixo do timeout de 60 s da central).
HEARTBEAT_INTERVAL_S = float(os.getenv("HEARTBEAT_INTERVAL_S", "30"))

# Idade máxima do dado. Se o último ponto do Influx (ou o dado retido na ponte,
# caso o Influx caia) for mais antigo que isso, a ponte IGNORA o dado e envia
# entradas=0, saidas=0 e lifetime=0 (em vez do valor velho).
# >>> É AQUI que você muda o tempo (padrão: 9000 s = 2 h 30 min).
# Obs.: não adianta ser maior que INFLUX_LOOKBACK (acima), pois o Influx
# só devolve pontos dentro dessa janela.
MAX_DATA_AGE_S = float(os.getenv("MAX_DATA_AGE_S", "9000"))

# ===================== HORÁRIO DE SILÊNCIO (noite) =====================
# Entre SLEEP_START_HOUR e SLEEP_END_HOUR a ponte NÃO consulta o Influx e NÃO
# publica nada no MQTT (alivia o servidor). Ao chegar SLEEP_END_HOUR ela volta
# sozinha e já publica na hora.
# >>> É AQUI que você muda os horários (padrão: para às 20h, volta às 6h).
# Horas inteiras 0-23, no fuso TIMEZONE. Janela que cruza a meia-noite é suportada.
SLEEP_ENABLED = _bool("SLEEP_ENABLED", True)    # False = nunca dorme (24 h ligado)
SLEEP_START_HOUR = int(os.getenv("SLEEP_START_HOUR", "20"))  # 20h: para de enviar
SLEEP_END_HOUR = int(os.getenv("SLEEP_END_HOUR", "6"))       # 6h: volta a enviar

# Fuso usado para decidir "20h" e "6h". O container costuma estar em UTC, por isso
# o fuso é explícito aqui (senão 20h UTC = 17h em Fortaleza).
TIMEZONE = os.getenv("TIMEZONE", "America/Fortaleza")
