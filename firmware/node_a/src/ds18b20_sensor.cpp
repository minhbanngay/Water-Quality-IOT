#include "ds18b20_sensor.h"

#include <Arduino.h>
#include <DallasTemperature.h>
#include <OneWire.h>

static OneWire* s_wire = nullptr;
static DallasTemperature* s_dt = nullptr;
static uint32_t s_started_ms = 0;

// 12-bit cần tối đa 750 ms để chuyển đổi (datasheet DS18B20, tCONV).
static constexpr uint32_t CONVERSION_MS = 750;

bool ds18b20_begin(uint8_t pin) {
  static OneWire wire(pin);
  static DallasTemperature dt(&wire);
  s_wire = &wire;
  s_dt = &dt;
  dt.begin();
  dt.setResolution(12);
  // Không chờ trong requestTemperatures(): nếu chờ, loop() bị chặn 750 ms mỗi chu kỳ.
  dt.setWaitForConversion(false);
  return dt.getDeviceCount() > 0;
}

void ds18b20_start_conversion() {
  if (!s_dt) return;
  s_dt->requestTemperatures();  // lệnh Skip ROM + Convert T: đủ cho bus chỉ có 1 cảm biến
  s_started_ms = millis();
}

bool ds18b20_conversion_done() { return millis() - s_started_ms >= CONVERSION_MS; }

bool ds18b20_read(float* temp_c) {
  if (!s_dt) return false;
  // getTempCByIndex tìm lại địa chỉ mỗi lần, nên rút/cắm lại cảm biến vẫn đọc tiếp được.
  float t = s_dt->getTempCByIndex(0);
  if (t == DEVICE_DISCONNECTED_C) return false;
  // 85.0 là giá trị thanh ghi sau khi cấp nguồn khi chưa đo xong: coi là không hợp lệ.
  if (t == 85.0f) return false;
  // Ngoài dải hợp lý cho nước trong bể thì nghi lỗi đường truyền.
  if (t < -10.0f || t > 85.0f) return false;
  *temp_c = t;
  return true;
}
