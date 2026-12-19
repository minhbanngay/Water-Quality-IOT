"""Đo đạc cho báo cáo (REQ-T2, T3, T5). Cần Gateway đang chạy (trừ khi chỉ đọc dữ liệu cũ).

    python tools/measure.py latency --n 30                     T3: Gateway -> Node A -> ACK
    python tools/measure.py latency --n 30 --via http://tank-bridge.local   T3: web Node B -> Node A -> ACK
    python tools/measure.py loss --packets 300 --label "1 m, thông thoáng"   T2: đặt chu kỳ 2 s, đếm, trả chu kỳ cũ
    python tools/measure.py loss --since 17:31 --until 17:55   T2: tính lại từ dữ liệu đã có trong ngày
    python tools/measure.py gaps --since 18:00                 T5: các lần mất dữ liệu và thời gian phục hồi

Kết quả in ra màn hình và nối thêm vào docs/evidence/p7_*.txt / .csv.
"""
import argparse
import csv
import json
import sqlite3
import statistics
import sys
import time
import urllib.request
from datetime import datetime
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DB = ROOT / "gateway" / "gateway.db"
OUT = ROOT / "docs" / "evidence"
GATEWAY = "http://127.0.0.1:8080"  # không dùng "localhost": Windows thử IPv6 trước, cộng thêm 2 s vào mọi phép đo


def call(url: str, body: dict | None = None, timeout: float = 8) -> dict:
    data = None if body is None else json.dumps(body).encode()
    req = urllib.request.Request(url, data=data, headers={"Content-Type": "application/json"})
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return json.load(r)


def hhmmss(ms: float) -> str:
    return datetime.fromtimestamp(ms / 1000).strftime("%H:%M:%S")


def today_ms(text: str) -> int:
    t = datetime.strptime(text, "%H:%M:%S" if text.count(":") == 2 else "%H:%M").time()
    return int(datetime.combine(datetime.now().date(), t).timestamp() * 1000)


def query(sql: str, *args) -> list:
    db = sqlite3.connect(f"file:{DB.as_posix()}?mode=ro", uri=True)
    try:
        return db.execute(sql, args).fetchall()
    finally:
        db.close()


def report(name: str, text: str) -> None:
    print(text)
    OUT.mkdir(parents=True, exist_ok=True)
    with open(OUT / f"p7_{name}.txt", "a", encoding="utf8") as f:
        f.write(f"[{datetime.now():%Y-%m-%d %H:%M:%S}]\n{text}\n\n")


def summary(values: list[float], unit: str = "ms") -> str:
    v = sorted(values)
    p95 = v[min(len(v) - 1, round(0.95 * (len(v) - 1)))]
    return (f"n={len(v)}  trung bình {statistics.mean(v):.1f} {unit}  min {v[0]:.1f}  max {v[-1]:.1f}  "
            f"trung vị {statistics.median(v):.1f}  p95 {p95:.1f}  độ lệch chuẩn {statistics.pstdev(v):.1f}")


# ---------- T3: độ trễ điều khiển ----------
def send_gateway(base: str, value: int) -> tuple[str, float, float | None]:
    t0 = time.perf_counter()
    r = call(base + "/api/command", {"cmd": "set_led", "value": value})
    return r["result"], (time.perf_counter() - t0) * 1000, r.get("latency_ms")


def send_node_b(base: str, value: int) -> tuple[str, float, float | None]:
    t0 = time.perf_counter()
    cmd_id = call(base + "/api/cmd", {"cmd": "set_led", "value": value})["cmd_id"]
    while time.perf_counter() - t0 < 4:
        r = call(f"{base}/api/ack?id={cmd_id}")
        if r["done"]:
            return r["result"], (time.perf_counter() - t0) * 1000, None
        time.sleep(0.01)
    return "timeout", (time.perf_counter() - t0) * 1000, None


def latency(a) -> None:
    send = send_node_b if a.via else send_gateway
    base = a.via or GATEWAY
    rows = []
    for i in range(a.n):
        # Cách nhau không đều để lệnh không rơi mãi vào cùng một pha của chu kỳ đo.
        time.sleep(a.pause + 0.37 * (i % 3))
        t0 = time.perf_counter()
        try:
            result, total, inner = send(base, (i + 1) % 2)
        except OSError:  # mạng LAN nghẽn: ghi lại thành một lần hỏng, không dừng phép đo
            result, total, inner = "http_timeout", (time.perf_counter() - t0) * 1000, None
        rows.append((i + 1, datetime.now().strftime("%H:%M:%S.%f")[:-3], result, round(total, 1), inner))
    try:
        send(base, 0)
    except OSError:
        pass
    name = "latency_web_node_b" if a.via else "latency_gateway"
    OUT.mkdir(parents=True, exist_ok=True)
    with open(OUT / f"p7_{name}_{datetime.now():%Y-%m-%d_%H%M%S}.csv", "w", newline="", encoding="utf8") as f:
        w = csv.writer(f)
        w.writerow(["n", "time", "result", "total_ms", "serial_to_ack_ms"])
        w.writerows(rows)
    ok = [r for r in rows if r[2] == "ok"]
    text = [f"T3 lệnh set_led từ {'web Node B' if a.via else 'Gateway'}: {len(ok)}/{len(rows)} ok"]
    if ok:
        text.append("  HTTP -> ACK -> HTTP : " + summary([r[3] for r in ok]))
        inner = [r[4] for r in ok if r[4] is not None]
        if inner:
            text.append("  Gateway gửi Serial -> nhận ACK: " + summary(inner))
    bad = [(r[0], r[2]) for r in rows if r[2] != "ok"]
    if bad:
        text.append(f"  không ok: {bad}")
    report(name, "\n".join(text))


# ---------- T2: tỉ lệ mất gói ----------
def loss_text(start: int, end: int, label: str) -> str:
    rows = query("SELECT received_ms, seq, node_uptime_ms, period_ms FROM samples "
                 "WHERE received_ms BETWEEN ? AND ? ORDER BY received_ms", start, end)
    if len(rows) < 2:
        return "không đủ dữ liệu"
    missing = bursts = longest = reboots = 0
    for p, q in zip(rows, rows[1:]):
        if q[2] < p[2]:  # Node A khởi động lại: seq về 0, không tính là mất gói
            reboots += 1
            continue
        gap = (q[1] - p[1] - 1) % 65536
        if gap:
            missing += gap
            bursts += 1
            longest = max(longest, gap)
    sent = len(rows) + missing
    return (f"T2 [{label}] {hhmmss(rows[0][0])}–{hhmmss(rows[-1][0])}, chu kỳ {rows[-1][3]} ms\n"
            f"  gửi {sent}, nhận {len(rows)}, mất {missing} = {100 * missing / sent:.2f}%  "
            f"({bursts} lần, dài nhất {longest} gói; Node A khởi động lại {reboots} lần)")


def loss(a) -> None:
    if a.since:
        end = today_ms(a.until) if a.until else int(time.time() * 1000)
        report("packet_loss", loss_text(today_ms(a.since), end, a.label))
        return
    old = query("SELECT period_ms FROM samples ORDER BY received_ms DESC LIMIT 1")[0][0]
    r = call(GATEWAY + "/api/command", {"cmd": "set_period", "value": 2000})
    if r["result"] != "ok":
        sys.exit(f"không đặt được chu kỳ 2 s: {r['result']}")
    try:
        start = int(time.time() * 1000)
        print(f"Đang đếm {a.packets} gói, khoảng {a.packets * 2 // 60 + 1} phút. Giữ nguyên vị trí hai mạch.", flush=True)
        time.sleep(a.packets * 2 + 2)
        report("packet_loss", loss_text(start, int(time.time() * 1000), a.label))
    finally:
        call(GATEWAY + "/api/command", {"cmd": "set_period", "value": old})


# ---------- T5: mất kết nối và phục hồi ----------
def gaps(a) -> None:
    start = today_ms(a.since)
    end = today_ms(a.until) if a.until else int(time.time() * 1000)
    rows = query("SELECT received_ms, seq, node_uptime_ms, period_ms FROM samples "
                 "WHERE received_ms BETWEEN ? AND ? ORDER BY received_ms", start, end)
    events = query("SELECT ts_ms, kind, detail FROM events WHERE ts_ms BETWEEN ? AND ? ORDER BY ts_ms", start, end)
    out = [f"T5 {hhmmss(start)}–{hhmmss(end)}"]
    for p, q in zip(rows, rows[1:]):
        if q[0] - p[0] <= 1.8 * (p[3] or 5000):
            continue
        lost = "Node A khởi động lại" if q[2] < p[2] else f"mất {(q[1] - p[1] - 1) % 65536} mẫu"
        out.append(f"  Ngắt {hhmmss(p[0])} -> có lại {hhmmss(q[0])}: {(q[0] - p[0]) / 1000:.1f} s, {lost}")
        for t, kind, detail in events:
            if p[0] <= t <= q[0] + 1500:
                out.append(f"      +{(t - p[0]) / 1000:6.1f} s  {kind}: {detail}")
    if len(out) == 1:
        out.append("  không có lần ngắt nào")
    report("recovery", "\n".join(out))


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(required=True)
    p = sub.add_parser("latency")
    p.add_argument("--n", type=int, default=30)
    p.add_argument("--pause", type=float, default=0.6)
    p.add_argument("--via", help="địa chỉ web Node B; bỏ trống = Gateway")
    p.set_defaults(run=latency)
    p = sub.add_parser("loss")
    p.add_argument("--packets", type=int, default=300)
    p.add_argument("--label", default="không ghi khoảng cách")
    p.add_argument("--since")
    p.add_argument("--until")
    p.set_defaults(run=loss)
    p = sub.add_parser("gaps")
    p.add_argument("--since", required=True)
    p.add_argument("--until")
    p.set_defaults(run=gaps)
    a = ap.parse_args()
    a.run(a)


if __name__ == "__main__":
    main()
