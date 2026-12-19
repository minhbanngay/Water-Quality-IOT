"""Trạng thái dùng chung giữa thread Serial, MQTT, web và vòng giám sát."""
import threading
from dataclasses import dataclass, field


@dataclass
class GatewayState:
    latest: dict | None = None          # dòng "data" mới nhất từ Node B
    last_data_ms: int = 0               # giờ laptop lúc nhận dòng data mới nhất
    node_a_online: bool = False
    serial_ok: bool = False
    mqtt_ok: bool = False
    led: bool | None = None             # cache từ data, dùng trả lời getStateLED
    period_ms: int | None = None        # cache từ data, dùng trả lời getSamplePeriod
    bridge_status: dict | None = None   # dòng "status" mới nhất của Node B
    lock: threading.Lock = field(default_factory=threading.Lock, repr=False)

    def snapshot(self) -> dict:
        with self.lock:
            return {
                "latest": dict(self.latest) if self.latest else None,
                "last_data_ms": self.last_data_ms,
                "node_a_online": self.node_a_online,
                "serial_ok": self.serial_ok,
                "mqtt_ok": self.mqtt_ok,
                "led": self.led,
                "period_ms": self.period_ms,
                "bridge_status": dict(self.bridge_status) if self.bridge_status else None,
            }
