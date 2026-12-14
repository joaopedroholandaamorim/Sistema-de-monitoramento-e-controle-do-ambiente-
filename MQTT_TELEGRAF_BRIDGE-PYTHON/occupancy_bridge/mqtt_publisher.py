"""Publicação MQTT. Payload idêntico ao do guia: {"entradas":3,"saidas":1,"ts_ms":...,"lifetime":320}"""
import json
import logging

import paho.mqtt.client as mqtt

import config

log = logging.getLogger("mqtt")


class MqttPublisher:
    def __init__(self) -> None:
        self._c = mqtt.Client(
            mqtt.CallbackAPIVersion.VERSION2, client_id=config.MQTT_CLIENT_ID
        )
        self._c.username_pw_set(config.MQTT_USER, config.MQTT_PASS)
        self._c.reconnect_delay_set(min_delay=1, max_delay=30)
        self._c.on_connect = self._on_connect
        self._c.on_disconnect = self._on_disconnect

    def start(self) -> None:
        # connect_async + loop_start: não falha se o broker ainda não subiu
        # e reconecta sozinho em background.
        self._c.connect_async(config.MQTT_HOST, config.MQTT_PORT, keepalive=30)
        self._c.loop_start()

    def stop(self) -> None:
        self._c.loop_stop()
        self._c.disconnect()

    def publish(self, entradas: int, saidas: int, ts_ms: int, lifetime: int) -> bool:
        """True se foi entregue ao cliente MQTT; False => tenta de novo no próximo ciclo.
        ts_ms    = instante do ENVIO MQTT (sempre novo, senão a central ignora).
        lifetime = idade REAL do dado no banco, em segundos. A ESP32-CAM decide
                   "dado expirado" olhando só este campo (ex.: lifetime > 300)."""
        if not self._c.is_connected():
            return False
        payload = json.dumps(
            {"entradas": entradas, "saidas": saidas, "ts_ms": ts_ms, "lifetime": lifetime},
            separators=(",", ":"),
        )
        info = self._c.publish(
            config.MQTT_TOPIC, payload, qos=config.MQTT_QOS, retain=config.MQTT_RETAIN
        )
        if info.rc != mqtt.MQTT_ERR_SUCCESS:
            return False
        log.info("-> %s %s", config.MQTT_TOPIC, payload)
        return True

    @staticmethod
    def _on_connect(client, userdata, flags, reason_code, properties):
        if reason_code == 0:
            log.info("Conectado ao broker %s:%s", config.MQTT_HOST, config.MQTT_PORT)
        else:
            log.error("Falha ao conectar: %s (usuário/senha?)", reason_code)

    @staticmethod
    def _on_disconnect(client, userdata, flags, reason_code, properties):
        log.warning("Desconectado do broker (%s); reconectando...", reason_code)
