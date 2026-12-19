"""Giao diện web của Gateway (T10, REQ-G4). Hợp đồng: docs/spec.md §5.

Flask chạy trong thread riêng. Lệnh từ web đi qua cùng CommandRouter với RPC CoreIOT,
nên cmd_id không trùng và kết quả luôn lấy theo ACK thật từ Node A.
"""
import os
import threading
import time
from typing import Callable

from flask import Flask, jsonify, request, send_from_directory

from . import GATEWAY_VERSION
from .command_router import CommandRouter
from .state import GatewayState
from .storage import SERIES, Storage

STATIC_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "static")
ALLOWED_CMDS = {"set_led", "set_period", "get_status", "set_tds_k"}
MAX_POINTS = 600            # biểu đồ không cần nhiều hơn số điểm ảnh ngang
MAX_MINUTES = 7 * 24 * 60


def _downsample(points: list, max_points: int) -> list:
    if len(points) <= max_points:
        return points
    step = len(points) / max_points
    return [points[int(i * step)] for i in range(max_points)] + [points[-1]]


def create_app(storage: Storage, router: CommandRouter, state: GatewayState,
               on_result: Callable[[dict, str], None] | None = None) -> Flask:
    app = Flask(__name__, static_folder=STATIC_DIR, static_url_path="/static")

    @app.get("/")
    def index():
        return send_from_directory(STATIC_DIR, "index.html")

    @app.get("/api/latest")
    def latest():
        snap = state.snapshot()
        data, last_ms = snap["latest"], snap["last_data_ms"]
        if data is None:  # gateway vừa khởi động lại: lấy bản ghi cuối trong SQLite để trang không trống
            row = storage.latest()
            if row:
                data, last_ms = dict(row), row["received_ms"]
        now = int(time.time() * 1000)
        return jsonify({
            "latest": data,
            "age_s": round((now - last_ms) / 1000, 1) if last_ms else None,
            "stale": not snap["node_a_online"],
            "links": {"serial": snap["serial_ok"], "coreiot": snap["mqtt_ok"], "node_a": snap["node_a_online"]},
            "led": snap["led"],
            "period_ms": snap["period_ms"],
            "bridge": snap["bridge_status"],
            "gateway_version": GATEWAY_VERSION,
            "server_ms": now,
        })

    @app.get("/api/history")
    def history():
        key = request.args.get("key", "tds_ppm")
        if key not in SERIES:
            return jsonify({"error": "bad_key", "allowed": sorted(SERIES)}), 400
        minutes = min(max(request.args.get("minutes", 60, type=float), 1), MAX_MINUTES)
        since = int(time.time() * 1000 - minutes * 60_000)
        points = storage.history(key, since, limit=50_000)
        simulated = storage.simulated_count(since) if key == "water_temperature_c" else 0
        return jsonify({"key": key, "minutes": minutes, "points": _downsample(points, MAX_POINTS),
                        "simulated": simulated})

    @app.get("/api/events")
    def events():
        limit = min(max(request.args.get("limit", 50, type=int), 1), 500)
        return jsonify(storage.events(limit))

    @app.post("/api/command")
    def command():
        body = request.get_json(silent=True) or {}
        cmd, value = body.get("cmd"), body.get("value", 0)
        if cmd not in ALLOWED_CMDS or not isinstance(value, (int, float)) or isinstance(value, bool):
            return jsonify({"result": "bad_request"}), 400
        if cmd != "set_tds_k":
            value = int(value)  # Node B làm tròn; gửi số nguyên cho rõ ràng trong log
        done = threading.Event()
        box: dict = {}

        def finished(r: dict) -> None:
            box.update(r)
            done.set()

        cmd_id = router.submit(cmd, value, finished)
        # Router tự trả "timeout" sau ack_timeout_s (vòng supervise quét 0,5 s/lần); +2 s là để phòng hờ.
        if not done.wait(router.timeout_s + 2):
            box = {"cmd": cmd, "result": "timeout"}
        if on_result:
            on_result(box, "web")
        return jsonify({"cmd_id": cmd_id, "cmd": cmd, "result": box.get("result"),
                        "value": box.get("value"), "latency_ms": box.get("latency_ms")})

    return app
