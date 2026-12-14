"""Leitura do último registro de ocupação no InfluxDB 2.x."""
import logging
from dataclasses import dataclass
from typing import Optional

from influxdb_client import InfluxDBClient

import config

log = logging.getLogger("influx")


@dataclass(frozen=True)
class OccupancySample:
    """Os 3 dados enviados aos módulos. Igualdade entre amostras = 'sem novidade'."""
    entradas: int
    saidas: int
    ts_ms: int  # Unix ms (o mesmo ts_ms que a CAM mandou, vindo do _time do ponto)


# last() por field -> group() junta tudo -> pivot põe entradas/saidas na mesma linha
_FLUX = f"""
from(bucket: "{config.INFLUX_BUCKET}")
  |> range(start: -{config.INFLUX_LOOKBACK})
  |> filter(fn: (r) => r._measurement == "{config.INFLUX_MEASUREMENT}")
  |> filter(fn: (r) => r._field == "{config.FIELD_ENTRADAS}" or r._field == "{config.FIELD_SAIDAS}")
  |> last()
  |> group()
  |> pivot(rowKey: ["_time"], columnKey: ["_field"], valueColumn: "_value")
  |> sort(columns: ["_time"])
  |> tail(n: 1)
"""


class OccupancyReader:
    def __init__(self) -> None:
        self._client = InfluxDBClient(
            url=config.INFLUX_URL,
            token=config.INFLUX_READ_TOKEN,
            org=config.INFLUX_ORG,
            timeout=10_000,  # ms
        )
        self._query = self._client.query_api()

    def latest(self) -> Optional[OccupancySample]:
        """Último ponto do bucket, ou None se não houver/estiver incompleto."""
        tables = self._query.query(_FLUX)
        for table in tables:
            for rec in table.records:
                v = rec.values
                entradas = v.get(config.FIELD_ENTRADAS)
                saidas = v.get(config.FIELD_SAIDAS)
                if entradas is None or saidas is None:
                    log.debug("Ponto incompleto, ignorando: %s", v)
                    return None
                ts_ms = round(rec.get_time().timestamp() * 1000)
                return OccupancySample(int(entradas), int(saidas), ts_ms)
        return None

    def close(self) -> None:
        self._client.close()
