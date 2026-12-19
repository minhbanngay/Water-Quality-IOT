# Lưu trữ: SHT40 qua RS485 (Modbus RTU tự viết)

Từ 18/12/2026 dự án **không dùng SHT40** nữa; nhiệt độ/độ ẩm không khí đo bằng DHT20 (I2C).
Code ở đây không được biên dịch (nằm ngoài `src/`), chỉ giữ lại để tham khảo. Muốn dùng lại:
chép về `src/`, khôi phục chân RS485 (GPIO17/18) và `SHT40_ADDR/SHT40_BAUD` trong `config.h`,
và khôi phục bit status SHT40 trong `shared/tank_protocol` (phải sửa `docs/spec.md` trước).
Không cần thì xóa cả thư mục này.
