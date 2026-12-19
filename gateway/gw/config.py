"""Đọc config.yaml. Hợp đồng: docs/spec.md §5."""
from dataclasses import dataclass

import yaml


@dataclass
class Config:
    serial_port: str
    serial_baud: int
    coreiot_host: str
    coreiot_port: int
    coreiot_token: str
    web_port: int
    web_host: str
    db_path: str
    ack_timeout_s: float
    stale_after_s: float


def load_config(path: str) -> Config:
    with open(path, encoding="utf-8") as f:
        raw = yaml.safe_load(f)
    token = str(raw["coreiot"]["token"]).strip()
    if not token or token.startswith("access-token-of"):
        raise ValueError("coreiot.token chưa được điền trong config.yaml")
    return Config(
        serial_port=raw["serial"]["port"],
        serial_baud=int(raw["serial"].get("baud", 115200)),
        coreiot_host=raw["coreiot"].get("host", "app.coreiot.io"),
        coreiot_port=int(raw["coreiot"].get("port", 1883)),
        coreiot_token=token,
        web_port=int(raw.get("web", {}).get("port", 8080)),
        web_host=str(raw.get("web", {}).get("host", "0.0.0.0")),
        db_path=raw.get("db_path", "gateway.db"),
        ack_timeout_s=float(raw.get("ack_timeout_s", 3)),
        stale_after_s=float(raw.get("stale_after_s", 15)),
    )
