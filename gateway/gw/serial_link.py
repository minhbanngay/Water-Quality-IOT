"""Kênh USB Serial tới Node B: mỗi dòng một JSON, dòng '#' là log. Hợp đồng: docs/spec.md §4–§5."""
import json
import logging
import threading
import time

import serial

log = logging.getLogger("serial")


class SerialLink:
    RETRY_S = 2.0

    def __init__(self, port: str, baud: int):
        self.port = port
        self.baud = baud
        self._ser: serial.Serial | None = None
        self._write_lock = threading.Lock()
        self._last_try = 0.0

    @property
    def connected(self) -> bool:
        return self._ser is not None and self._ser.is_open

    def open(self) -> bool:
        """Mở cổng; nếu đang lỗi thì chỉ thử lại mỗi 2 s (rút/cắm cáp USB)."""
        if self.connected:
            return True
        if time.monotonic() - self._last_try < self.RETRY_S:
            return False
        self._last_try = time.monotonic()
        try:
            s = serial.Serial()
            s.port, s.baudrate, s.timeout = self.port, self.baud, 0.5
            # DTR/RTS = False: không kích mạch auto-reset của ESP32 DevKit khi mở cổng.
            s.dtr = False
            s.rts = False
            s.open()
            self._ser = s
            log.info("opened %s @ %d", self.port, self.baud)
            return True
        except serial.SerialException as e:
            log.debug("open %s failed: %s", self.port, e)
            return False

    def _drop(self, reason: Exception) -> None:
        log.warning("serial lost: %s", reason)
        try:
            if self._ser:
                self._ser.close()
        finally:
            self._ser = None

    def read_message(self, timeout: float) -> dict | None:
        """Trả về một object JSON, hoặc None nếu hết giờ / dòng log / dòng hỏng."""
        if not self.open():
            time.sleep(min(timeout, 0.5))
            return None
        try:
            self._ser.timeout = timeout
            raw = self._ser.readline()
        except (serial.SerialException, OSError) as e:
            self._drop(e)
            return None
        if not raw:
            return None
        line = raw.decode("utf-8", "replace").strip()
        if not line:
            return None
        if line.startswith("#"):
            # Dòng OTA ghi ở mức INFO để gateway.log có minh chứng cập nhật (REQ-C4).
            log.log(logging.INFO if "OTA" in line else logging.DEBUG, "NodeB %s", line[1:].strip())
            return None
        try:
            msg = json.loads(line)
        except json.JSONDecodeError:
            log.warning("bad JSON from Node B: %.120s", line)
            return None
        return msg if isinstance(msg, dict) else None

    def send_command(self, cmd_id: int, cmd: str, value) -> None:
        payload = json.dumps({"t": "cmd", "id": cmd_id, "cmd": cmd, "value": value}, separators=(",", ":"))
        with self._write_lock:
            if not self.connected:
                raise ConnectionError("serial not connected")
            try:
                self._ser.write((payload + "\n").encode())
            except (serial.SerialException, OSError) as e:
                self._drop(e)
                raise ConnectionError(str(e)) from e
        log.info("-> %s", payload)

    def close(self) -> None:
        if self._ser:
            self._ser.close()
            self._ser = None
