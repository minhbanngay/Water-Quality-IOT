# BTL IoT — Context (bản chốt)

Cập nhật: **06/12/2026**. File này chỉ chứa **quyết định đã chốt** và **dữ kiện phần cứng**. Chi tiết code → `spec.md`; tiến độ → `plan.md`; nghiệm thu → `checklist.md`.

## 1. Đề tài và ràng buộc

- **Đề tài:** Hệ thống IoT giám sát nhiệt độ nước, TDS và nhiệt độ/độ ẩm không khí quanh bể chứa.
- **Bắt buộc:** CoreIOT (`app.coreiot.io`, nền ThingsBoard) + YoloUNO ESP32-S3.
- **Nhóm 1 người.** Hạn nộp: chưa biết (tuần 16).
- **Điểm:** `min(8, công nghệ) + báo cáo (≤2) + min(1, nâng cao)`, tối đa 10. Chỉ tính phần có minh chứng (ảnh/log/video/code).
- **Nộp:** báo cáo PDF `[MaLop]_[MaNhom]_BaoCaoIoT.pdf` theo mẫu (`BaoCaoMau_BaiTapLon_IoT.docx`); bảng tự đánh giá; GitHub có README + lịch sử commit; video demo 5–10 phút; ≥5 tài liệu tham khảo; khai báo dùng AI; số đo thực tế lặp lại (trung bình, min/max).

## 2. Kiến trúc chốt

```
DS18B20 ─1-Wire─┐
TDS ─────ADC────┤ Node A: YoloUNO ESP32-S3 ──ESP-NOW──► Node B: ESP32 DevKit V1 ──USB Serial (JSON lines)──► Gateway: laptop (Python)
SHT40 ─RS485────┘   (đọc, lọc, bù nhiệt)    ◄──lệnh/ACK──   (web local T07, OTA T14)                          (web local T10, SQLite)
                                                                   │ MQTT (device "tank-bridge")                   │ MQTT (device "tank-monitor")
                                                                   └──────────────► CoreIOT ◄────────────────────────┘
                                                                         dashboard T11, RuleChain T12, notification T13, OTA T14
```

- **Node A** đọc cả 3 cảm biến, gửi gói dữ liệu, nhận lệnh (chu kỳ đo, LED, hệ số TDS) và trả ACK.
- **Node B** chỉ làm cầu nối, không gắn cảm biến. Wi-Fi STA vào router (phục vụ web và OTA); kênh ESP-NOW = kênh router; Node A tự dò kênh.
- **Gateway laptop** đẩy telemetry lên CoreIOT dưới device `tank-monitor`, nhận RPC, chuyển lệnh xuống và chờ ACK.
- **OTA (phương án a):** Node B tự kết nối CoreIOT dưới device riêng `tank-bridge` và kéo firmware bằng cơ chế OTA của ThingsBoard. Chỉ OTA Node B; không OTA Node A.

## 3. Công nghệ đăng ký

| Mã | Nội dung | Điểm |
|---|---|---:|
| T02 | Modbus RTU RS485 (SHT40) | 1,0 |
| T06 | ESP-NOW hai chiều A↔B | 1,5 |
| T07 | Webserver trên ESP32 Node B | 1,0 |
| T08 | Gateway PC: tổng hợp, gửi lên, phân phối lệnh xuống | 1,0 |
| T10 | Giao diện giám sát/điều khiển trên Gateway PC | 1,0 |
| T11 | Dashboard CoreIOT từ template, tùy biến | 1,0 |
| T12 | RuleChain thông minh | 1,0 |
| T13 | Notification thực nhận | 0,5 |
| T14 | OTA qua CoreIOT (Node B) | +2,0 |
| **Tổng** | trước áp trần 8 | **10,0** |

Mở rộng chỉ làm nếu dư thời gian: T15 (đồng bộ Gateway API, +2), N06 (dashboard sự kiện, +1 nâng cao), T09 (AI). Không đăng ký T01/T03/T04/T05.

## 4. Công cụ chốt

- **PlatformIO + framework Arduino, C++ (`.h/.cpp`)**. Hai project: `firmware/node_a`, `firmware/node_b`; thư viện dùng chung `shared/tank_protocol`.
- **Gateway: Python 3.10+**: `pyserial`, `paho-mqtt>=2.0`, `flask`, `pyyaml`, SQLite (thư viện chuẩn).
- Gói ESP-NOW nhị phân (packed, có version, seq, CRC16). Kênh ESP32↔laptop dùng JSON mỗi dòng, 115200 baud.
- Không commit token/mật khẩu: dùng `secrets.example.h` / `config.example.yaml`.

## 5. Phần cứng (đã có đủ)

Ảnh và pinout: `IOT-devices/Linh_kien/`, `IOT-devices/So_do_chan/`. **Nguồn:** USB-C từ laptop → YoloUNO → cấp cho cảm biến. Node B cấp nguồn bằng USB riêng.

| Linh kiện | Dữ kiện đã xác minh từ tài liệu |
|---|---|
| **SHT40-PVC-RS485** (hshop) | Nguồn 5–28 VDC. Modbus RTU **8N1, mặc định 4800 baud, địa chỉ 1** (giữ nguyên). FC03: thanh ghi `0x0000` = RH×10, `0x0001` = T×10 (int16, bù 2). Đọc cả hai: `01 03 00 00 00 02 C4 0B`. Làm mới 2 s. Dây: nâu V+, đen V−, vàng/xanh lá A, xanh dương B. Vỏ PVC không chống nước. |
| **MKE-M20 RS485-TTL** | MAX13487E, **tự đổi hướng (không DE/RE)**. Nguồn 5 V; logic TTL 3,3/5 V (nhà sản xuất ghi nối trực tiếp ESP32 được). **TXD module → RX MCU, RXD module → TX MCU.** Có GDT/TVS, **không cách ly** → GND chung. Chưa rõ chức năng JP1: giữ nguyên trạng thái xuất xưởng. |
| **MKE-S15 DS18B20** | 1-Wire, đầu dò −55…125 °C, ±0,5 °C. Header 3P: `S` tín hiệu, `+` nguồn, `−` GND. Tài liệu ghi nguồn 5 V nhưng cảm biến phía Domino ghi 3,3 V; không rõ mức kéo lên chân S. |
| **TDS Meter V1.0** (hàng giá rẻ) | 3,3–5 V, ra analog 0–2,3 V, 0–1000 ppm, shop công bố ±5% F.S. (chưa kiểm chứng). Dây: đỏ VCC, đen GND, vàng Analog. |
| **YoloUNO** | ESP32-S3-WROOM-1. NeoPixel onboard GPIO45. |
| **ESP32 DevKit V1** | ESP32-D0WD, CH340, UART0 dành cho USB. LED onboard GPIO2. |

**Không có đồng hồ vạn năng** → chọn cấu hình an toàn mà không cần đo (bảng dưới).

## 6. Bảng đấu nối chốt (Node A — YoloUNO)

| Tín hiệu | Chân YoloUNO | Nguồn module | Lý do |
|---|---|---|---|
| TDS Analog | **A0 = GPIO1** (ADC1_CH0) | **3V3** | ADC1 không xung đột Wi-Fi; ra ≤2,3 V |
| DS18B20 `S` | **D2 = GPIO5** | **3V3** | Cấp 3,3 V thì chân S không thể vượt 3,3 V. Nếu không đọc được mới thử 5 V (xem rủi ro) |
| RS485 RXD (vào module) | **D8 = GPIO17** (UART1 TX) | **5V** | Chân trống, không dính UART0/USB |
| RS485 TXD (ra module) | **D9 = GPIO18** (UART1 RX) | — | Theo nhà sản xuất: logic tương thích 3,3 V |
| SHT40 V+ / V− | 5V / GND của YoloUNO | — | A↔A, B↔B vào terminal MKE-M20 |
| LED điều khiển | NeoPixel **GPIO45** onboard | — | Minh chứng lệnh điều khiển, không cần thêm linh kiện |
| GND | GND chung cho mọi module | — | Bắt buộc với RS485 không cách ly |

Node B không đấu thêm gì; LED GPIO2 báo trạng thái.

## 7. Rủi ro còn mở (xử lý trong `plan.md`)

1. **SHT40 cần tối thiểu 5 V** mà 5 V qua USB có thể sụt dưới 5 V. Nếu Modbus timeout liên tục: thử cổng USB khác hoặc hub có nguồn.
2. **Mức logic TXD của MKE-M20 và chân S của MKE-S15 chưa đo được.** Đang dựa vào công bố "tương thích 3,3 V" của nhà sản xuất. Nên mượn đồng hồ vạn năng trước khi cấp 5 V cho MKE-S15.
3. Cấu hình PlatformIO của YoloUNO (dung lượng flash, USB-CDC hay UART0 qua chip USB) cần xác nhận khi nạp lần đầu.
4. TDS giá rẻ: hệ số `k` phải hiệu chuẩn bằng dung dịch chuẩn; chưa có thì ghi rõ "chưa hiệu chuẩn".

## 8. Nguyên tắc

- Ưu tiên chuỗi đo → truyền → hiển thị → điều khiển hai chiều chạy được trước, sau đó mới OTA và mở rộng.
- Không ghi lỗi cảm biến thành số 0; dữ liệu cũ phải đánh dấu `stale`.
- Bù nhiệt TDS dùng nhiệt độ **nước** (DS18B20), không dùng nhiệt độ không khí.
- Trạng thái hiển thị dùng từ: "trong/ngoài ngưỡng cấu hình", "lỗi cảm biến", "mất kết nối". Không kết luận "nước uống được" hay "nhiễm độc"; TDS chỉ là chỉ số ước lượng từ độ dẫn điện.
- Không bịa số liệu đo. Không tuyên bố đạt điểm khi chưa có minh chứng.
- Code phải kèm giải thích đủ để tự bảo vệ khi vấn đáp.

## 9. Tài liệu tham khảo

- Trong repo: `docs/SHT RS485 Modbus-RTU Temperature Humidity Sensor.pdf`, `docs/CoreIOT_Guide_VI.pdf` (MQTT topic, RPC, dashboard), `docs/Manual_Lab_ESP32_WebServer_VI.pdf`, `docs/ThongBao_BaiTapLon_IoT.docx`, `docs/BaoCaoMau_BaiTapLon_IoT.docx`.
- MKE-M20: https://github.com/makereduvn/MKE-M20-RS485-TTL-GDT-MODULE
- MKE-S15: https://github.com/makereduvn/MKE-S15-DS18B20-WATERPROOF-TEMPERATURE-SENSOR
- ESP-NOW: https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/network/esp_now.html
- ADC Arduino-ESP32: https://docs.espressif.com/projects/arduino-esp32/en/latest/api/adc.html
- DS18B20 datasheet: https://www.analog.com/media/en/technical-documentation/data-sheets/ds18b20.pdf
- ThingsBoard Device API / OTA: https://thingsboard.io/docs/reference/mqtt-api/ , https://thingsboard.io/docs/user-guide/ota-updates/
- TDS DFRobot SEN0244 (chỉ tham khảo công thức): https://wiki.dfrobot.com/sen0244
