"""Gateway laptop (T08): Node B <-> CoreIOT.

Luồng:
  thread serial : đọc JSON từ Node B -> lưu SQLite -> publish telemetry; ACK -> CommandRouter
  thread paho   : nhận RPC từ CoreIOT -> CommandRouter -> lệnh xuống Node B -> ACK -> RPC response
  thread web    : Flask (gw/web.py), giao diện T10 ở cổng web.port
  thread chính  : mỗi 0,5 s quét timeout lệnh và phát hiện mất dữ liệu (F09)
Chạy: python main.py [--config config.yaml]
"""
import argparse
import logging
import os
import signal
import threading
import time
from logging.handlers import RotatingFileHandler

from gw import GATEWAY_VERSION
from gw.command_router import CommandRouter
from gw.config import Config, load_config
from gw.coreiot_client import CoreIotClient
from gw.serial_link import SerialLink
from gw.state import GatewayState
from gw.storage import Storage
from gw.web import create_app

log = logging.getLogger("gateway")

# Bit trạng thái trong DataPacket.status (shared/tank_protocol/tank_protocol.h)
STATUS_BITS = {
    0x01: "ds18b20_err", 0x02: "tds_err", 0x08: "tds_uncompensated", 0x10: "dht20_err",
    0x40: "water_temperature_simulated",  # REQ-A8: DS18B20 hỏng, nhiệt độ nước là giá trị mô phỏng
    # 0x04, 0x20: SHT40 cũ (đã bỏ 18/12), không còn dùng
}
TELEMETRY_KEYS = ("water_temperature_c", "tds_ppm", "tds_mv", "air_temperature_c", "air_humidity_pct")


def now_ms() -> int:
    return int(time.time() * 1000)


def decode_status(status: int) -> list[str]:
    return [name for bit, name in STATUS_BITS.items() if status & bit]


def as_bool(v) -> bool | None:
    if isinstance(v, bool):
        return v
    if isinstance(v, (int, float)):
        return bool(v)
    if isinstance(v, str) and v.strip().lower() in ("true", "1", "on", "false", "0", "off"):
        return v.strip().lower() in ("true", "1", "on")
    return None


class Gateway:
    def __init__(self, cfg: Config):
        self.cfg = cfg
        self.state = GatewayState()
        self.storage = Storage(cfg.db_path)
        self.link = SerialLink(cfg.serial_port, cfg.serial_baud)
        self.router = CommandRouter(self.link, cfg.ack_timeout_s)
        self.cloud = CoreIotClient(cfg.coreiot_host, cfg.coreiot_port, cfg.coreiot_token)
        self.cloud.set_rpc_handler(self.on_rpc)
        self.cloud.add_on_connect(self.publish_all_attributes)
        self._stop = threading.Event()
        self._last_status_bits: int | None = None

    # ---------- Serial: dữ liệu từ Node B ----------
    def serial_loop(self) -> None:
        was_ok = None
        while not self._stop.is_set():
            msg = self.link.read_message(timeout=0.5)
            ok = self.link.connected
            if ok != was_ok:
                with self.state.lock:
                    self.state.serial_ok = ok
                self.storage.log_event("serial", f"{self.cfg.serial_port} {'connected' if ok else 'disconnected'}")
                was_ok = ok
            if not msg:
                continue
            kind = msg.get("t")
            if kind == "data":
                self.on_data(msg)
            elif kind == "ack":
                self.router.handle_ack(msg)
            elif kind == "status":
                with self.state.lock:
                    old = self.state.bridge_status
                    self.state.bridge_status = msg
                if old and old.get("fw") != msg.get("fw"):
                    self.storage.log_event("node_b", f"firmware {old.get('fw')} -> {msg.get('fw')}")

    def on_data(self, msg: dict) -> None:
        rx = now_ms()
        self.storage.insert_sample(msg, rx)
        came_back = False
        with self.state.lock:
            self.state.latest = msg
            self.state.last_data_ms = rx
            self.state.led = bool(msg.get("led"))
            self.state.period_ms = msg.get("period_ms")
            if not self.state.node_a_online:
                self.state.node_a_online = came_back = True
        if came_back:
            self.storage.log_event("node_a", "online (data received)")
            self.cloud.publish_attributes({"node_a_online": True})

        status = int(msg.get("status", 0))
        if status != self._last_status_bits:
            self.storage.log_event("sensor", f"status=0x{status:02X} {decode_status(status) or ['all ok']}")
            self._last_status_bits = status

        # Trường null (cảm biến lỗi) không gửi lên, để biểu đồ không bị kéo về 0 (REQ-G1).
        values = {k: msg[k] for k in TELEMETRY_KEYS if msg.get(k) is not None}
        values["sample_seq"] = msg.get("seq")
        values["sensor_status"] = status
        self.cloud.publish_telemetry(values, ts_ms=rx)

    # ---------- RPC từ CoreIOT (REQ-G2) ----------
    def on_rpc(self, request_id: str, method: str, params) -> None:
        respond = lambda result: self.cloud.send_rpc_response(request_id, result)  # noqa: E731
        with self.state.lock:
            led, period = self.state.led, self.state.period_ms

        if method == "getStateLED":
            respond(bool(led))
        elif method == "getSamplePeriod":
            respond(period)
        elif method == "setStateLED":
            on = as_bool(params)
            if on is None:
                respond({"error": "bad_params"})
                return
            self.router.submit("set_led", int(on), lambda r: self._after_set(r, respond, "led"))
        elif method == "setSamplePeriod":
            try:
                ms = int(float(params))
            except (TypeError, ValueError):
                respond({"error": "bad_params"})
                return
            self.router.submit("set_period", ms, lambda r: self._after_set(r, respond, "period"))
        elif method == "getStatus":
            self.router.submit("get_status", 0, lambda r: self._after_status(r, respond))
        else:
            respond({"error": "unknown_method"})

    def apply_result(self, r: dict, source: str) -> None:
        """Sau mỗi lệnh (RPC hoặc web): cập nhật cache, attribute CoreIOT, ghi event. Dùng chung để
        bấm LED trên web thì switch trên dashboard cũng đổi theo, và ngược lại."""
        cmd, result, value = r.get("cmd"), r.get("result"), r.get("value")
        if result != "ok":
            # ghi cả lệnh thất bại để có minh chứng send_failed/timeout khi mất Node A/Node B
            self.storage.log_event("command", f"{source} {cmd} {result} ({r.get('latency_ms')} ms)")
            return
        if cmd == "set_led":
            with self.state.lock:
                self.state.led = bool(value)
            self.cloud.publish_attributes({"led_state": bool(value)})
        elif cmd == "set_period":
            with self.state.lock:
                self.state.period_ms = value
            self.cloud.publish_attributes({"sample_period_ms": value})
        self.storage.log_event("command", f"{source} {cmd}={value} ok ({r.get('latency_ms')} ms)")

    def _after_set(self, r: dict, respond, what: str) -> None:
        self.apply_result(r, "rpc")
        if r.get("result") != "ok":
            respond({"error": r.get("result"), "value": r.get("value")})
        elif what == "led":
            respond(bool(r.get("value")))  # trạng thái LED THỰC TẾ từ Node A, widget switch hiển thị theo giá trị này
        else:
            respond(r.get("value"))

    def _after_status(self, r: dict, respond) -> None:
        self.apply_result(r, "rpc")
        if r.get("result") != "ok":
            respond({"error": r.get("result")})
            return
        v = int(r.get("value", 0))
        snap = self.state.snapshot()
        respond({
            "sensor_status": v & 0xFF,
            "sensor_flags": decode_status(v & 0xFF),
            "led": bool((v >> 8) & 1),
            "node_a_online": snap["node_a_online"],
            "period_ms": snap["period_ms"],
            "bridge": snap["bridge_status"],
        })

    def publish_all_attributes(self) -> None:
        snap = self.state.snapshot()
        attrs = {"gateway_version": GATEWAY_VERSION, "node_a_online": snap["node_a_online"]}
        if snap["led"] is not None:
            attrs["led_state"] = snap["led"]
        if snap["period_ms"] is not None:
            attrs["sample_period_ms"] = snap["period_ms"]
        self.cloud.publish_attributes(attrs)

    # ---------- Giám sát: timeout lệnh, mất dữ liệu, trạng thái MQTT (REQ-G3) ----------
    def supervise_once(self) -> None:
        self.router.sweep_timeouts(time.monotonic())
        went_stale = False
        with self.state.lock:
            mqtt_ok = self.cloud.connected
            mqtt_changed = mqtt_ok != self.state.mqtt_ok
            self.state.mqtt_ok = mqtt_ok
            period_s = (self.state.period_ms or 5000) / 1000
            stale_after = max(self.cfg.stale_after_s, 3 * period_s)  # chu kỳ dài thì chờ lâu hơn
            if self.state.node_a_online and now_ms() - self.state.last_data_ms > stale_after * 1000:
                self.state.node_a_online = False
                went_stale = True
        if mqtt_changed:
            self.storage.log_event("coreiot", "connected" if mqtt_ok else "disconnected")
        if went_stale:
            self.storage.log_event("node_a", f"offline (no data > {stale_after:.0f} s)")
            self.cloud.publish_attributes({"node_a_online": False})
            log.warning("Node A data stale (> %.0f s)", stale_after)

    def run(self) -> None:
        self.storage.log_event("gateway", f"start v{GATEWAY_VERSION}")
        self.cloud.start()
        threading.Thread(target=self.serial_loop, name="serial", daemon=True).start()
        threading.Thread(target=self.web_loop, name="web", daemon=True).start()
        try:
            while not self._stop.is_set():
                self.supervise_once()
                time.sleep(0.5)
        finally:
            self.storage.log_event("gateway", "stop")
            self.cloud.stop()
            self.link.close()
            self.storage.close()

    def web_loop(self) -> None:
        app = create_app(self.storage, self.router, self.state, on_result=self.apply_result)
        logging.getLogger("werkzeug").setLevel(logging.WARNING)  # không ghi log mỗi lần trang hỏi dữ liệu (2 s/lần)
        log.info("web: http://%s:%d", "localhost" if self.cfg.web_host in ("0.0.0.0", "127.0.0.1") else self.cfg.web_host,
                 self.cfg.web_port)
        try:
            app.run(host=self.cfg.web_host, port=self.cfg.web_port, threaded=True, use_reloader=False)
        except OSError as e:  # cổng bận: gateway vẫn chạy phần Serial/MQTT (web là phần phụ)
            log.error("web server failed: %s", e)

    def stop(self) -> None:
        self._stop.set()


def setup_logging(verbose: bool) -> None:
    fmt = logging.Formatter("%(asctime)s %(levelname)-7s %(name)-8s %(message)s")
    console = logging.StreamHandler()
    console.setFormatter(fmt)
    file = RotatingFileHandler("gateway.log", maxBytes=2_000_000, backupCount=3, encoding="utf-8")
    file.setFormatter(fmt)
    root = logging.getLogger()
    root.setLevel(logging.DEBUG if verbose else logging.INFO)
    root.addHandler(console)
    root.addHandler(file)


def main() -> None:
    here = os.path.dirname(os.path.abspath(__file__))
    ap = argparse.ArgumentParser(description="Water-Quality-IOT gateway")
    ap.add_argument("--config", default=os.path.join(here, "config.yaml"))
    ap.add_argument("-v", "--verbose", action="store_true", help="in cả log '#' của Node B")
    args = ap.parse_args()
    os.chdir(here)  # db và log nằm cạnh main.py
    setup_logging(args.verbose)
    gw = Gateway(load_config(args.config))
    signal.signal(signal.SIGINT, lambda *_: gw.stop())  # Ctrl+C dừng gọn
    log.info("gateway v%s, serial %s, CoreIOT %s:%d", GATEWAY_VERSION, gw.cfg.serial_port, gw.cfg.coreiot_host,
             gw.cfg.coreiot_port)
    gw.run()


if __name__ == "__main__":
    main()
