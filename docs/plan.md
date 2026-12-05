# Plan — tiến độ theo giai đoạn

Không ghi ngày. Làm theo thứ tự; **chỉ sang giai đoạn sau khi các mục "Xong khi" đã đạt** và đã lưu minh chứng vào `docs/evidence/`. Đánh dấu `[x]` ngay khi xong để AI biết đang ở đâu.

**Trạng thái hiện tại:** P0 — khung repo và firmware kiểm tra đã build được. Còn: nạp lên board, ghi MAC, tạo device CoreIOT.

## P0 — Chuẩn bị môi trường
- [x] Tạo cấu trúc repo theo `spec.md §0`, `git init`, `.gitignore` (secrets.h, config.yaml, *.db, .pio). Repo: https://github.com/minhbanngay/Water-Quality-IOT
- [x] Tạo 2 project PlatformIO và `shared/tank_protocol` (chỉ header + crc16 + hàm seal/check). Cả hai build OK với espressif32@6.9.0. CRC đã đối chiếu 3 khung mẫu trong datasheet SHT40.
- [ ] Nạp blink và in MAC cho cả hai board. Ghi MAC vào `config.h`. Xác nhận cấu hình board YoloUNO (flash, Serial qua USB-CDC hay UART0).
- [ ] Tạo tài khoản CoreIOT, 2 device `tank-monitor`, `tank-bridge`; lưu token vào file secrets local.
- Xong khi: cả hai board build/nạp được, in được MAC; `pio test` hoặc sketch test cho `crc16_modbus` khớp ví dụ `01 03 00 00 00 02` → `C4 0B`.

## P1 — Đọc từng cảm biến riêng lẻ (Node A) — REQ-A1..A4, A7
- [ ] DS18B20 cấp 3,3 V trên GPIO5 → đọc nhiệt độ ổn định (so với nhiệt kế/cảm nhận nước ấm–lạnh).
- [ ] TDS trên GPIO1 cấp 3,3 V → log mV trong không khí, nước máy, nước tinh khiết; hàm `tds_compute_ppm` có test với giá trị tay.
- [ ] Modbus tự viết + SHT40 qua MKE-M20 (GPIO17/18, 4800 8N1) → log khung TX/RX hex và giá trị. Nếu timeout: đảo TX/RX, kiểm A/B, nguồn 5 V (rủi ro #1 trong context).
- [ ] Ghép 3 cảm biến trong vòng lặp không chặn, status bit đúng khi rút từng cảm biến.
- Xong khi: log 10 phút liên tục không treo; rút/cắm lại từng cảm biến thì status bật/tắt đúng.

## P2 — ESP-NOW hai chiều — REQ-P1..P4, A5, A6, B1, B2
- [ ] Node A gửi DataPacket; Node B nhận, kiểm CRC, đếm `seq_gaps`, in log.
- [ ] Node B gửi CmdPacket (tạm thời gõ lệnh qua Serial Monitor); Node A áp dụng và gửi ACK; LED NeoPixel đổi thật.
- [ ] Dò kênh: đổi kênh Node B (giả lập router khác kênh) → Node A tự tìm lại.
- Xong khi: chạy ≥300 gói, đổi chu kỳ và LED từ Node B đều có ACK đúng giá trị thực tế.

## P3 — Gateway laptop + CoreIOT telemetry/RPC — REQ-S1..S2, G1..G3, G5, C5
- [ ] Node B xuất JSON lines; log `#` tách biệt.
- [ ] `SerialLink` + `Storage` → lưu SQLite; `CoreIotClient` publish telemetry (kiểm tab Latest telemetry).
- [ ] RPC: `setStateLED`, `getStateLED`, `setSamplePeriod`, `getSamplePeriod`, `getStatus` qua `CommandRouter` có timeout.
- [ ] Mất kết nối: rút USB Node B, tắt Node A, ngắt mạng → stale/event/phục hồi.
- Xong khi: switch LED trên CoreIOT bật/tắt LED thật và giữ đúng trạng thái sau khi tải lại trang.

## P4 — Hai giao diện local — REQ-B3, G4
- [ ] Web Node B (T07): `/`, `/api/data`, `/api/cmd`, `/api/ack`; mDNS.
- [ ] Web Gateway (T10): thẻ số đo, biểu đồ lịch sử, trạng thái liên kết, điều khiển, bảng event.
- Xong khi: điều khiển LED/chu kỳ từ cả 2 giao diện, kết quả hiển thị theo ACK; ảnh chụp cả hai.

## P5 — Dashboard, RuleChain, Notification — REQ-C1..C3
- [ ] Dashboard từ template + tùy biến; export JSON.
- [ ] Server attribute ngưỡng; RuleChain alarm có `hold_samples` và ngưỡng phục hồi; RPC `setStateLED` làm hành động.
- [ ] Notification khi tạo/xóa alarm, không lặp.
- Xong khi: nhúng đầu dò vào nước muối loãng (TDS tăng) → alarm + LED + notification; trở lại nước thường → clear + notification phục hồi.

## P6 — OTA Node B — REQ-B4, B5, C4
- [ ] Tích hợp `ota_client` (ThingsBoard SDK, bản đã ghim). Kiểm tra trước API OTA trên CoreIOT bằng một bản firmware nhỏ.
- [ ] Build 1.0.1, upload lên CoreIOT, gán cho `tank-bridge`, quan sát `fw_state` và web/Serial hiển thị version mới.
- [ ] Thử checksum sai/firmware hỏng → không mất bản đang chạy.
- Xong khi: video quá trình 1.0.0 → 1.0.1, đường dữ liệu vẫn chạy sau cập nhật.

## P7 — Đo đạc và hồ sơ — REQ-T1..T6
- [ ] Chạy các phép đo trong `checklist.md` mục Đo đạc; script trong `tools/` tính trung bình/min/max.
- [ ] README (cài đặt, cấu hình, chạy), ảnh sơ đồ đấu nối, báo cáo theo mẫu, bảng tự đánh giá T-code ↔ minh chứng, khai báo dùng AI, ≥5 tài liệu tham khảo.
- [ ] Video demo 5–10 phút theo thứ tự: phần cứng → số đo → ESP-NOW log → web Node B → Gateway → CoreIOT dashboard → RuleChain/notification → OTA → mất kết nối/phục hồi.

## P8 — Mở rộng (chỉ khi P0–P7 xong)
- T15: Gateway API (`v1/gateway/*`) thay Device API cho `tank-monitor`. Kiểm tra quyền "Is gateway" trên CoreIOT trước.
- N06: dashboard sự kiện (bắt đầu/kết thúc alarm, lịch sử).
