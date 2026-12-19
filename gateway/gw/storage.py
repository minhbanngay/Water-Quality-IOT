"""Lưu lịch sử số đo và sự kiện vào SQLite. Hợp đồng: docs/spec.md §5."""
import sqlite3
import threading
import time

# key telemetry -> cột SQLite. Danh sách trắng, nên tham số "key" từ web không thể chèn SQL.
SERIES = {
    "water_temperature_c": "water_temperature_c",
    "tds_ppm": "tds_ppm",
    "tds_mv": "tds_mv",
    "air_temperature_c": "air_temperature_c",
    "air_humidity_pct": "air_humidity_pct",
}


class Storage:
    def __init__(self, db_path: str):
        # Một kết nối dùng chung cho nhiều thread, tự khóa bằng self._lock.
        self._db = sqlite3.connect(db_path, check_same_thread=False)
        self._lock = threading.Lock()
        with self._lock:
            self._db.executescript(
                """
                CREATE TABLE IF NOT EXISTS samples (
                    received_ms INTEGER NOT NULL,
                    seq INTEGER, node_uptime_ms INTEGER,
                    water_temperature_c REAL, tds_ppm REAL, tds_mv INTEGER,
                    air_temperature_c REAL, air_humidity_pct REAL,
                    air_source TEXT,  -- cột cũ thời còn SHT40; giữ để DB cũ vẫn mở được, nay luôn NULL
                    status INTEGER, led INTEGER, period_ms INTEGER
                );
                CREATE INDEX IF NOT EXISTS idx_samples_time ON samples(received_ms);
                CREATE TABLE IF NOT EXISTS events (
                    ts_ms INTEGER NOT NULL, kind TEXT NOT NULL, detail TEXT
                );
                """
            )
            self._db.commit()

    def insert_sample(self, sample: dict, received_ms: int) -> None:
        row = (
            received_ms, sample.get("seq"), sample.get("up"),
            sample.get("water_temperature_c"), sample.get("tds_ppm"), sample.get("tds_mv"),
            sample.get("air_temperature_c"), sample.get("air_humidity_pct"), sample.get("air_source"),
            sample.get("status"), sample.get("led"), sample.get("period_ms"),
        )
        with self._lock:
            self._db.execute("INSERT INTO samples VALUES (?,?,?,?,?,?,?,?,?,?,?,?)", row)
            self._db.commit()

    def latest(self) -> dict | None:
        with self._lock:
            cur = self._db.execute("SELECT * FROM samples ORDER BY received_ms DESC LIMIT 1")
            row = cur.fetchone()
            cols = [c[0] for c in cur.description]
        return dict(zip(cols, row)) if row else None

    def history(self, key: str, since_ms: int, limit: int = 2000) -> list[tuple[int, float]]:
        col = SERIES.get(key)
        if col is None:
            raise KeyError(key)
        with self._lock:
            rows = self._db.execute(
                f"SELECT received_ms, {col} FROM samples WHERE received_ms >= ? AND {col} IS NOT NULL "
                "ORDER BY received_ms DESC LIMIT ?",
                (since_ms, limit),
            ).fetchall()
        return list(reversed(rows))

    def simulated_count(self, since_ms: int) -> int:
        """Số mẫu có nhiệt độ nước mô phỏng (status bit 0x40, REQ-A8), để giao diện không trình bày như số đo thật."""
        with self._lock:
            return self._db.execute(
                "SELECT COUNT(*) FROM samples WHERE received_ms >= ? AND (status & 64)", (since_ms,)
            ).fetchone()[0]

    def log_event(self, kind: str, detail: str) -> None:
        with self._lock:
            self._db.execute("INSERT INTO events VALUES (?,?,?)", (int(time.time() * 1000), kind, detail))
            self._db.commit()

    def events(self, limit: int = 100) -> list[dict]:
        with self._lock:
            rows = self._db.execute(
                "SELECT ts_ms, kind, detail FROM events ORDER BY ts_ms DESC LIMIT ?", (limit,)
            ).fetchall()
        return [{"ts_ms": t, "kind": k, "detail": d} for t, k, d in rows]

    def close(self) -> None:
        with self._lock:
            self._db.close()
