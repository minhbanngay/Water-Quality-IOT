// DS18B20 qua 1-Wire, đọc không chặn. Hợp đồng: docs/spec.md §2.
#pragma once
#include <stdint.h>

bool ds18b20_begin(uint8_t pin);     // false nếu lúc khởi động chưa thấy cảm biến (vẫn đọc lại được sau khi cắm)
void ds18b20_start_conversion();     // ra lệnh đo rồi trả về ngay
bool ds18b20_conversion_done();      // đã đủ 750 ms (độ phân giải 12-bit)
bool ds18b20_read(float* temp_c);    // false nếu mất kết nối, giá trị reset 85 °C hoặc ngoài [-10, 85]
