"""Cấp cmd_id, gửi lệnh xuống Node B, ghép ACK về đúng người gọi, xử lý timeout. Hợp đồng: docs/spec.md §5."""
import logging
import random
import threading
import time
from typing import Callable

from .serial_link import SerialLink

log = logging.getLogger("router")


class CommandRouter:
    MAX_ID = 32767  # Gateway dùng 1..32767; web Node B dùng 32768..65535 (REQ-B2)

    def __init__(self, link: SerialLink, timeout_s: float):
        self.link = link
        self.timeout_s = timeout_s
        # Bắt đầu ngẫu nhiên: Node A bỏ qua lệnh trùng id với lệnh trước, nên sau khi gateway khởi động lại
        # mà lại bắt đầu từ 1 thì lệnh đầu tiên có thể bị coi là trùng (REQ-B2).
        self._next_id = random.randint(1, self.MAX_ID)
        self._pending: dict[int, tuple[str, float, float, Callable[[dict], None]]] = {}
        self._lock = threading.Lock()

    def submit(self, cmd: str, value, on_done: Callable[[dict], None]) -> int:
        with self._lock:
            cmd_id = self._next_id
            self._next_id = 1 if self._next_id >= self.MAX_ID else self._next_id + 1
            now = time.monotonic()
            self._pending[cmd_id] = (cmd, now, now + self.timeout_s, on_done)
        try:
            self.link.send_command(cmd_id, cmd, value)
        except ConnectionError:
            self._finish(cmd_id, {"id": cmd_id, "cmd": cmd, "result": "no_serial"})
        return cmd_id

    def handle_ack(self, ack: dict) -> None:
        cmd_id = ack.get("id")
        if not isinstance(cmd_id, int) or cmd_id > self.MAX_ID:
            return  # ACK của lệnh gõ tay / web Node B, không phải của gateway
        if not self._finish(cmd_id, ack):
            log.info("late or unknown ack id=%s ignored", cmd_id)

    def sweep_timeouts(self, now: float) -> None:
        with self._lock:
            expired = [(i, cmd) for i, (cmd, _, deadline, _) in self._pending.items() if now >= deadline]
        for cmd_id, cmd in expired:
            self._finish(cmd_id, {"id": cmd_id, "cmd": cmd, "result": "timeout"})

    def _finish(self, cmd_id: int, result: dict) -> bool:
        with self._lock:
            entry = self._pending.pop(cmd_id, None)
        if entry is None:
            return False
        cmd, started, _, on_done = entry
        result = dict(result)
        result["latency_ms"] = round((time.monotonic() - started) * 1000)  # phục vụ đo REQ-T3
        log.info("<- %s id=%d %s value=%s (%d ms)", cmd, cmd_id, result.get("result"), result.get("value"),
                 result["latency_ms"])
        try:
            on_done(result)  # gọi ngoài khóa để callback được phép submit lệnh mới
        except Exception:
            log.exception("on_done callback failed")
        return True
