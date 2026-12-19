// DHT20 (AHT20 bên trong) qua I2C 0x38, cảm biến nhiệt độ/độ ẩm không khí duy nhất. Hợp đồng: docs/spec.md §2, REQ-A3.
#pragma once

bool dht20_begin(int sda_pin, int scl_pin);         // false nếu lúc khởi động chưa thấy cảm biến
void dht20_start_measurement();                     // gửi lệnh đo, trả về ngay (cảm biến cần ~80 ms)
bool dht20_read(float* air_temp_c, float* air_rh);  // gọi sau >= 80 ms; false nếu lỗi I2C/CRC/còn bận
