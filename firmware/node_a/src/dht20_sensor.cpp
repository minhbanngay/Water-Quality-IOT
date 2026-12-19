#include "dht20_sensor.h"

#include <Arduino.h>
#include <DHT20.h>
#include <Wire.h>

static DHT20 s_dht(&Wire);
static bool s_requested = false;

bool dht20_begin(int sda_pin, int scl_pin) {
  Wire.begin(sda_pin, scl_pin, 100000);  // I2C chuẩn 100 kHz
  // Rút cảm biến khi đang chạy thì I2C không được treo lâu: giới hạn 20 ms mỗi giao dịch.
  Wire.setTimeOut(20);
  return s_dht.begin();  // chỉ kiểm tra có thiết bị trả lời ở địa chỉ 0x38
}

void dht20_start_measurement() {
  // Lệnh 0xAC 0x33 0x00: cảm biến tự đo ~80 ms. Thư viện tự khởi tạo lại thanh ghi nếu cảm biến vừa cắm vào.
  // Hỏi địa chỉ 0x38 trước: không có cảm biến thì bỏ qua, tránh core in lỗi [E] Wire mỗi chu kỳ.
  s_requested = s_dht.isConnected() && s_dht.requestData() == 0;
}

bool dht20_read(float* air_temp_c, float* air_rh) {
  if (!s_requested) return false;
  s_requested = false;
  if (s_dht.isMeasuring()) return false;  // bit busy trong byte trạng thái vẫn = 1
  if (s_dht.readData() != 7) return false;  // readData trả về số byte đọc được (7) khi thành công
  if (s_dht.convert() != DHT20_OK) return false;  // gồm kiểm tra CRC8 của 6 byte dữ liệu
  float t = s_dht.getTemperature();
  float rh = s_dht.getHumidity();
  // Dải làm việc của DHT20: -40..80 °C, 0..100 %RH.
  if (t < -40.0f || t > 80.0f || rh < 0.0f || rh > 100.0f) return false;
  *air_temp_c = t;
  *air_rh = rh;
  return true;
}
