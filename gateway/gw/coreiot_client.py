"""MQTT tới CoreIOT theo Device API (ThingsBoard). Hợp đồng: docs/spec.md §5.

Topic dùng:
  v1/devices/me/telemetry          gateway -> CoreIOT  số đo
  v1/devices/me/attributes         gateway -> CoreIOT  client attribute (led_state, ...)
  v1/devices/me/rpc/request/+      CoreIOT -> gateway  lệnh từ dashboard / RuleChain
  v1/devices/me/rpc/response/{id}  gateway -> CoreIOT  kết quả lệnh
"""
import json
import logging
import threading
from collections import deque
from typing import Any, Callable

import paho.mqtt.client as mqtt

log = logging.getLogger("coreiot")

RPC_REQUEST = "v1/devices/me/rpc/request/"


class CoreIotClient:
    def __init__(self, host: str, port: int, token: str):
        self.host, self.port = host, port
        self._rpc_handler: Callable[[str, str, Any], None] | None = None
        self._on_connect_hooks: list[Callable[[], None]] = []
        # Telemetry phát sinh lúc mất mạng: giữ tối đa 2000 mẫu (kèm ts) để đẩy bù khi kết nối lại (REQ-G3).
        self._backlog: deque[str] = deque(maxlen=2000)
        self._backlog_lock = threading.Lock()
        self._connected = False
        self._client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id="tank-gateway")
        self._client.username_pw_set(token)  # CoreIOT: access token là username, không cần password
        self._client.on_connect = self._on_connect
        self._client.on_disconnect = self._on_disconnect
        self._client.on_message = self._on_message
        self._client.reconnect_delay_set(min_delay=1, max_delay=30)

    @property
    def connected(self) -> bool:
        return self._connected

    def add_on_connect(self, fn: Callable[[], None]) -> None:
        self._on_connect_hooks.append(fn)

    def start(self) -> None:
        # connect_async + loop_start: thread của paho tự kết nối và tự kết nối lại khi rớt mạng.
        self._client.connect_async(self.host, self.port, keepalive=60)
        self._client.loop_start()

    def stop(self) -> None:
        self._client.loop_stop()
        self._client.disconnect()

    def set_rpc_handler(self, fn: Callable[[str, str, Any], None]) -> None:
        self._rpc_handler = fn

    def publish_telemetry(self, values: dict, ts_ms: int | None = None) -> bool:
        payload = json.dumps({"ts": ts_ms, "values": values} if ts_ms else values, separators=(",", ":"))
        if not self._connected:
            with self._backlog_lock:
                self._backlog.append(payload)
            return False
        return self._publish("v1/devices/me/telemetry", payload)

    def publish_attributes(self, attrs: dict) -> bool:
        if not self._connected:
            return False
        return self._publish("v1/devices/me/attributes", json.dumps(attrs, separators=(",", ":")))

    def send_rpc_response(self, request_id: str, result: Any) -> None:
        # CoreIOT chỉ chấp nhận request id dạng số; topic sai làm server ngắt kết nối.
        if not str(request_id).isdigit():
            log.warning("skip RPC response for invalid request id %r", request_id)
            return
        # QoS 0: phản hồi trễ cũng vô ích (widget đã timeout), và tránh paho gửi lặp lại sau khi kết nối lại.
        self._publish(f"v1/devices/me/rpc/response/{request_id}", json.dumps(result, separators=(",", ":")), qos=0)

    # --- nội bộ ---
    def _publish(self, topic: str, payload: str, qos: int = 1) -> bool:
        info = self._client.publish(topic, payload, qos=qos)
        return info.rc == mqtt.MQTT_ERR_SUCCESS

    def _on_connect(self, client, userdata, flags, reason_code, properties):
        if reason_code != 0:
            log.error("connect refused: %s (sai token?)", reason_code)
            return
        self._connected = True
        log.info("connected to %s:%d", self.host, self.port)
        client.subscribe(RPC_REQUEST + "+", qos=1)
        with self._backlog_lock:
            pending = list(self._backlog)
            self._backlog.clear()
        for payload in pending:
            self._publish("v1/devices/me/telemetry", payload)
        if pending:
            log.info("flushed %d buffered telemetry messages", len(pending))
        for hook in self._on_connect_hooks:
            hook()

    def _on_disconnect(self, client, userdata, flags, reason_code, properties):
        self._connected = False
        log.warning("disconnected: %s (paho sẽ tự kết nối lại)", reason_code)

    def _on_message(self, client, userdata, msg):
        if not msg.topic.startswith(RPC_REQUEST):
            return
        request_id = msg.topic[len(RPC_REQUEST):]
        try:
            req = json.loads(msg.payload)
        except json.JSONDecodeError:
            log.warning("bad RPC payload: %r", msg.payload)
            return
        method, params = req.get("method", ""), req.get("params")
        log.info("RPC %s %s(%s)", request_id, method, params)
        if self._rpc_handler:
            try:
                self._rpc_handler(request_id, method, params)
            except Exception:
                log.exception("RPC handler failed")
                self.send_rpc_response(request_id, {"error": "internal"})
