"""Ponte InfluxDB (bucket occupancy) -> MQTT (wsn/occupancy/contagem)."""
import logging
import signal
import threading
import time
from datetime import datetime, timedelta, timezone
from typing import Optional, Tuple

import config
from influx_reader import OccupancyReader, OccupancySample
from mqtt_publisher import MqttPublisher

log = logging.getLogger("main")

try:
    from zoneinfo import ZoneInfo
    _TZ = ZoneInfo(config.TIMEZONE)
except Exception:  # sem tzdata na imagem: Fortaleza é UTC-3 fixo (sem horário de verão)
    _TZ = timezone(timedelta(hours=-3))


def _em_silencio() -> bool:
    """True entre SLEEP_START_HOUR e SLEEP_END_HOUR (config.py), no fuso TIMEZONE."""
    if not config.SLEEP_ENABLED:
        return False
    h = datetime.now(_TZ).hour
    ini, fim = config.SLEEP_START_HOUR, config.SLEEP_END_HOUR
    if ini == fim:
        return False
    if ini < fim:
        return ini <= h < fim
    return h >= ini or h < fim      # cruza a meia-noite (ex.: 20h -> 6h)


def _valores_para_enviar(
    sample: Optional[OccupancySample], now_ms: int
) -> Tuple[int, int, int, bool]:
    """(entradas, saidas, lifetime_s, antigo).

    lifetime_s = idade REAL do registro no banco, em segundos (agora - _time do ponto).
    Ambos em Unix epoch (UTC): o _time do Influx já vem com fuso e é convertido
    para epoch no influx_reader, então não há erro de fuso (ex.: 3 h de diferença).
    Trava em 0 para não enviar negativo por pequena diferença de relógio.

    Dado ausente (Influx não devolveu nada) OU mais velho que MAX_DATA_AGE_S
    (config.py, padrão 2 h 30) => o dado do banco é ignorado e vai tudo zerado:
    entradas=0, saidas=0 e lifetime=0.
    """
    if sample is None:
        return 0, 0, 0, True
    lifetime_s = max(0, (now_ms - sample.ts_ms) // 1000)
    if lifetime_s > config.MAX_DATA_AGE_S:
        return 0, 0, 0, True   # <- lifetime também vai 0 (não a idade real)
    return sample.entradas, sample.saidas, lifetime_s, False


def main() -> None:
    logging.basicConfig(
        level=logging.INFO, format="%(asctime)s %(levelname)s [%(name)s] %(message)s"
    )

    stop = threading.Event()
    for sig in (signal.SIGINT, signal.SIGTERM):
        signal.signal(sig, lambda *_: stop.set())

    reader = OccupancyReader()
    pub = MqttPublisher()
    pub.start()

    current = None          # último dado lido (fica retido aqui se o Influx cair)
    last_sample = None      # dado que originou o último envio
    last_values = None      # (entradas, saidas) do último envio
    last_pub_t = None       # time.monotonic() do último envio
    last_ts_ms = 0          # último ts_ms enviado (garante que nunca repete)
    was_stale = False
    first_read = True

    dormindo = False

    while not stop.is_set():
        if _em_silencio():
            if not dormindo:
                log.info("Horário de silêncio (%02d h-%02d h): sem consultar Influx nem publicar",
                         config.SLEEP_START_HOUR, config.SLEEP_END_HOUR)
                dormindo = True
            last_pub_t = None   # ao acordar, o primeiro envio sai na hora
            stop.wait(config.POLL_INTERVAL_S)
            continue
        if dormindo:
            log.info("Fim do horário de silêncio: retomando envios")
            dormindo = False

        try:
            sample = reader.latest()
        except Exception as exc:  # Influx fora do ar, token inválido etc.
            log.warning("Erro lendo InfluxDB: %s", exc)
            sample = None

        if sample is not None:
            current = sample

        now_ms = int(time.time() * 1000)
        entradas, saidas, lifetime_s, stale = _valores_para_enviar(current, now_ms)
        if stale != was_stale:
            if stale:
                log.warning("Dado ausente/mais antigo que %.0f s -> enviando 0 e 0",
                            config.MAX_DATA_AGE_S)
            else:
                log.info("Dado recente de novo; voltando a enviar a contagem real")
            was_stale = stale

        now_m = time.monotonic()
        if first_read and not config.PUBLISH_ON_START:
            # só registra; o primeiro envio sai no próximo heartbeat ou dado novo
            last_sample, last_values, last_pub_t = current, (entradas, saidas), now_m
        else:
            mudou = (current, (entradas, saidas)) != (last_sample, last_values)
            heartbeat = (
                last_pub_t is None
                or now_m - last_pub_t >= config.HEARTBEAT_INTERVAL_S
            )
            if mudou or heartbeat:
                ts_ms = max(now_ms, last_ts_ms + 1)  # momento do ENVIO; sempre novo (central ignora repetido)
                if pub.publish(entradas, saidas, ts_ms, lifetime_s):
                    last_sample, last_values = current, (entradas, saidas)
                    last_pub_t, last_ts_ms = now_m, ts_ms
        first_read = False

        stop.wait(config.POLL_INTERVAL_S)

    pub.stop()
    reader.close()


if __name__ == "__main__":
    main()
