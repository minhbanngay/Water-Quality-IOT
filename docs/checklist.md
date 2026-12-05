# Checklist nghiệm thu

Cách dùng: làm xong một REQ thì kiểm theo cột "Cách kiểm"; đạt thì đánh `[x]` và ghi đường dẫn minh chứng (trong `docs/evidence/`). Cột "Mã" là mã công nghệ dùng trong bảng tự đánh giá của báo cáo.

## Chức năng

| ✓ | REQ | Cách kiểm | Minh chứng cần lưu | Mã |
|---|---|---|---|---|
| [ ] | P1 | Build cả 2 node với cùng header; `static_assert` không lỗi | — | T06 |
| [ ] | P2 | Gửi gói sửa 1 byte (test) → bị loại, `rx_bad` tăng | log | T06 |
| [ ] | P3/P4 | Gửi lại cùng `cmd_id` → chỉ thực thi 1 lần, vẫn có ACK | log | T06 |
| [ ] | A1 | Log 10 phút, không treo, chu kỳ đúng ±100 ms | log | — |
| [ ] | A2 | Tính tay 1 mẫu (mV, T) khớp `tds_ppm` | ảnh tính + log | — |
| [ ] | A3 | Log hex khung FC03 TX/RX; nhiệt độ/độ ẩm hợp lý so với thực tế phòng | log hex, ảnh | T02 |
| [ ] | A4/S1 | Rút từng cảm biến → bit status bật, JSON trường đó `null`, không có số 0 giả | log, ảnh UI | — |
| [ ] | A5 | Đổi kênh router/Node B → Node A tìm lại kênh, dữ liệu tiếp tục | log | T06 |
| [ ] | A6 | `set_period 1000` → ACK `bad_arg`; `set_period 10000` → ACK ok, chu kỳ đổi thật | log | T06 |
| [ ] | B1 | ≥300 gói, `seq_gaps` khớp số gói mất tính từ seq | log | T06 |
| [ ] | B2 | Lệnh từ web và gateway cùng lúc → mỗi bên nhận đúng ACK của mình | log | T06 |
| [ ] | B3 | Web Node B hiển thị và điều khiển; kết quả theo ACK | ảnh, video | T07 |
| [ ] | B4 | Tắt router → Serial/gateway vẫn nhận dữ liệu | log | — |
| [ ] | B5/C4 | OTA 1.0.0 → 1.0.1; `fw_state` đủ các bước; firmware lỗi không làm hỏng máy | ảnh CoreIOT, log, video | T14 |
| [ ] | G1 | Latest telemetry trên CoreIOT có đủ key; SQLite có bản ghi | ảnh | T08 |
| [ ] | G2 | Mỗi RPC trong bảng trả kết quả đúng; tắt Node A → `timeout` | ảnh, log | T08 |
| [ ] | G3 | Rút USB/tắt Node A/ngắt mạng → stale + event; phục hồi → event | ảnh, log | — |
| [ ] | G4 | Giao diện Gateway đủ thành phần, điều khiển chạy | ảnh, video | T10 |
| [ ] | G5 | `git grep` token/mật khẩu = rỗng | — | — |
| [ ] | C1 | Dashboard từ template, đã tùy biến; export JSON | ảnh, json | T11 |
| [ ] | C2 | Vượt ngưỡng < `hold_samples` → không alarm; ≥ → alarm + LED bật; về dưới ngưỡng phục hồi → clear + LED tắt | ảnh RuleChain, ảnh alarm, video | T12 |
| [ ] | C3 | Nhận notification thật khi tạo/clear, không lặp | ảnh hộp thư/thông báo | T13 |
| [ ] | C5 | Tắt gateway → CoreIOT báo inactive sau timeout | ảnh | — |

## Đo đạc (ghi bảng: số lần, trung bình, min, max)

| ✓ | REQ | Phép đo | Điều kiện ghi kèm |
|---|---|---|---|
| [ ] | T1 | TDS so với chuẩn/tham chiếu, ≥10 lần/mẫu, trước và sau hiệu chuẩn `k` | dung dịch, nhiệt độ nước |
| [ ] | T2 | Mất gói ESP-NOW ≥300 gói × ≥2 khoảng cách | khoảng cách, vật cản, kênh |
| [ ] | T3 | Trễ lệnh gateway/web → ACK, ≥20 lần | nguồn lệnh |
| [ ] | T4 | Trễ RPC CoreIOT → phản hồi; vượt ngưỡng → notification | mạng sử dụng |
| [ ] | T5 | Thời gian phát hiện và phục hồi cho từng kịch bản lỗi | kịch bản |
| [ ] | T6 | Thời gian OTA, kích thước firmware | Wi-Fi |

## Hồ sơ nộp

- [ ] README: cài PlatformIO/Python, cấu hình secrets, nạp, chạy gateway, import dashboard/rulechain.
- [ ] Sơ đồ đấu nối và sơ đồ kiến trúc trong báo cáo.
- [ ] Bảng tự đánh giá: mã → tính năng → vị trí minh chứng (mục báo cáo/thời điểm video/file).
- [ ] Ghi rõ phần kế thừa (code mẫu CoreIOT, thư viện) và phần tự phát triển; khai báo dùng AI.
- [ ] ≥5 tài liệu tham khảo, có trích dẫn trong nội dung.
- [ ] Video 5–10 phút, có link trong báo cáo.
- [ ] Repo public/được cấp quyền, lịch sử commit đều.
