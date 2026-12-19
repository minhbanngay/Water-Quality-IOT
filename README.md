# Water-Quality-IOT

Hệ thống IoT giám sát nhiệt độ nước, TDS và nhiệt độ/độ ẩm không khí quanh bể chứa. Bài tập lớn môn Internet of Things (CoreIOT + YoloUNO ESP32-S3).

```
DS18B20, TDS, DHT20 (I2C) ─► Node A: YoloUNO ESP32-S3 ─ESP-NOW─► Node B: ESP32 DevKit ─USB Serial─► Gateway (Python, laptop) ─MQTT─► CoreIOT
```

> Trạng thái: **P7 — đo đạc và hồ sơ**. Tiến độ chi tiết ở [docs/plan.md](docs/plan.md).

## Cấu trúc

| Thư mục | Nội dung |
|---|---|
| `firmware/node_a` | PlatformIO, YoloUNO: đọc cảm biến, gửi ESP-NOW |
| `firmware/node_b` | PlatformIO, ESP32 DevKit V1: cầu nối ESP-NOW ↔ Serial, web local, OTA |
| `shared/tank_protocol` | Định dạng gói ESP-NOW và CRC16-Modbus dùng chung |
| `gateway` | Gateway Python: Serial ↔ CoreIOT MQTT, giao diện web local, SQLite |
| `coreiot` | Dashboard và RuleChain export từ CoreIOT (nhập lại: Dashboards / Rule chains → Add → Import) |
| `tools` | Script sinh dashboard/RuleChain từ template, script đo đạc |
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

```bash
python main.py        # thêm -v để in cả log "#" của Node B
```

Gateway đọc JSON từ Node B, lưu `gateway.db` (SQLite), gửi telemetry lên device `tank-monitor` và trả lời RPC: `setStateLED`, `getStateLED`, `setSamplePeriod`, `getSamplePeriod`, `getStatus`. Log ghi ra `gateway.log`.

## Hai giao diện web

| Web | Chạy ở đâu | Khởi động | Địa chỉ |
| --- | --- | --- | --- |
| Node B (T07) | trên ESP32 Node B | tự chạy khi Node B có điện và vào được Wi-Fi (`secrets.h`) | `http://tank-bridge.local` hoặc IP in trong log Node B |
| Gateway (T10) | trên laptop, cùng tiến trình gateway | `python main.py` trong `gateway/` | `http://localhost:8080`, điện thoại: `http://<IP laptop>:8080` |

- Sau khi nạp firmware Node B, router có thể từ chối khoảng 1 phút; Node B tự thử lại Wi-Fi mỗi 60 s.
- Không mở Serial Monitor ở cổng của Node B khi gateway đang chạy (hai bên tranh cổng COM).
- Lần đầu chạy gateway, Windows có thể hỏi quyền mạng cho Python: chọn Allow (Private) để điện thoại vào được.

## Cập nhật Node B từ xa (OTA)

1. Đổi `FW_VERSION` của `env:node_b_ota` trong `firmware/node_b/platformio.ini`, rồi chạy `python tools/make_ota.py`. File nằm ở `coreiot/ota/`, không chứa Wi-Fi hay token.
2. CoreIOT → Advanced features → OTA updates → Add package: title `tank-bridge`, đúng version, device profile `default`, chọn file `.bin`.
3. Devices → `tank-bridge` → sửa → Assigned firmware → chọn bản mới. Node B tự tải (khoảng 1–2 phút), kiểm tra SHA-256, khởi động lại rồi báo `fw_state = UPDATED` ở Latest telemetry.

Nếu bản mới treo hoặc không nối lại được CoreIOT trong 180 s, Node B tự quay về bản cũ và báo `FAILED`. Nạp qua USB bằng `env:node_b` (cần làm một lần đầu để lưu Wi-Fi/token vào NVS). Nếu trên CoreIOT còn gán bản khác, Node B sẽ tự cập nhật lại theo bản đó.

## Bảo mật

Không commit `secrets.h` và `config.yaml` (đã có trong `.gitignore`).
