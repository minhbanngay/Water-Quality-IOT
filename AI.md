# AI.md — đọc file này trước tiên

Dự án: BTL IoT giám sát nước bể chứa (YoloUNO + ESP32 + Gateway Python + CoreIOT). Người dùng làm một mình, trao đổi bằng tiếng Việt.

## Đọc gì, khi nào
| Việc | Đọc |
|---|---|
| Mọi phiên | `AI.md` + `docs/plan.md` (dòng "Trạng thái hiện tại" và mục đang làm) |
| Viết/sửa code một module | Mục tương ứng trong `docs/spec.md` (Node A §2, Node B §3, Serial §4, Gateway §5, CoreIOT §6) + `shared/tank_protocol/tank_protocol.h` |
| Đấu nối, chân GPIO, thông số cảm biến | `docs/context.md` §5–§7 |
| Kiểm tra đã đạt chưa / minh chứng | `docs/checklist.md` |
| Báo cáo, điểm, phạm vi | `docs/context.md` §1, §3, §8 |

Không đọc lại PDF/docx trong `docs/` nếu thông tin đã có trong `context.md`.

## Quy tắc
1. Chữ ký hàm trong `spec.md` là hợp đồng. Muốn đổi thì đề xuất và sửa spec trước, sau đó mới sửa code.
2. Xong một việc thì cập nhật `[x]` trong `plan.md` (và dòng trạng thái). Chỉ đánh `[x]` trong `checklist.md` khi người dùng xác nhận đã chạy thật.
3. Không bịa số liệu đo và không tuyên bố đạt điểm khi chưa có minh chứng.
4. Không commit secrets (`secrets.h`, `config.yaml`).
5. Code: C++ Arduino trên PlatformIO; không dùng `delay()` dài trong `loop()`; xử lý lệnh ngoài callback; comment ngắn giải thích "vì sao" để người dùng bảo vệ khi vấn đáp.
6. Sau mỗi module, giải thích ngắn gọn luồng hoạt động và cách kiểm tra theo `checklist.md`.
