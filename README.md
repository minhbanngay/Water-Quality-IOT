# Water-Quality-IOT

Hệ thống IoT giám sát nhiệt độ nước, TDS và nhiệt độ/độ ẩm không khí quanh bể chứa. Bài tập lớn môn Internet of Things (CoreIOT + YoloUNO ESP32-S3).

```
DS18B20, TDS, SHT40 (RS485) ─► Node A: YoloUNO ESP32-S3 ─ESP-NOW─► Node B: ESP32 DevKit ─USB Serial─► Gateway (Python, laptop) ─MQTT─► CoreIOT
```

> Trạng thái: **P0 — dựng khung dự án**. Tiến độ chi tiết ở [docs/plan.md](docs/plan.md).

## Cấu trúc

| Thư mục | Nội dung |
|---|---|
| `firmware/node_a` | PlatformIO, YoloUNO: đọc cảm biến, gửi ESP-NOW |
| `firmware/node_b` | PlatformIO, ESP32 DevKit V1: cầu nối ESP-NOW ↔ Serial, web local, OTA |
| `shared/tank_protocol` | Định dạng gói ESP-NOW và CRC16-Modbus dùng chung |
| `gateway` | Gateway Python: Serial ↔ CoreIOT MQTT, giao diện web local, SQLite |
| `coreiot` | Dashboard và RuleChain export từ CoreIOT |
| `tools` | Script đo đạc |
| `docs` | [context](docs/context.md), [spec](docs/spec.md), [plan](docs/plan.md), [checklist](docs/checklist.md) |

## Build firmware

Cần [PlatformIO](https://platformio.org/) (VS Code extension hoặc PlatformIO Core).

```bash
cd firmware/node_b
cp src/secrets.example.h src/secrets.h   # điền Wi-Fi, token
pio run -t upload && pio device monitor

cd ../node_a
pio run -e node_a -t upload && pio device monitor
# Nếu Serial Monitor không hiện chữ: pio run -e node_a_uart -t upload
```

## Gateway

```bash
cd gateway
python -m venv .venv && .venv/Scripts/activate   # Windows
pip install -r requirements.txt
cp config.example.yaml config.yaml              # điền cổng COM, token
```

Gateway sẽ được hiện thực ở giai đoạn P3.

## Bảo mật

Không commit `secrets.h` và `config.yaml` (đã có trong `.gitignore`).
