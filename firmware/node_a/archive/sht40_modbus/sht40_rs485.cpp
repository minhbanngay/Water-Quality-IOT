#include "sht40_rs485.h"

#include "config.h"

bool sht40_begin() {
  modbus_begin(Serial1, SHT40_BAUD, PIN_RS485_RX, PIN_RS485_TX);
  return true;
}

ModbusResult sht40_read(float* air_temp_c, float* air_rh) {
  // Một lệnh đọc 2 thanh ghi liên tiếp: 0x0000 = độ ẩm x10, 0x0001 = nhiệt độ x10.
  uint16_t regs[2];
  ModbusResult r = modbus_read_holding(SHT40_ADDR, 0x0000, 2, regs);
  if (r != MB_OK) return r;
  float rh = regs[0] / 10.0f;
  // Nhiệt độ âm được gửi dạng bù 2: ép sang int16_t, ví dụ 0xFF33 -> -205 -> -20,5 °C.
  float t = int16_t(regs[1]) / 10.0f;
  // Ngoài dải làm việc của cảm biến (-40..60 °C, 0..100 %RH) thì coi khung là sai.
  if (rh < 0.0f || rh > 100.0f || t < -40.0f || t > 60.0f) return MB_BAD_FRAME;
  *air_rh = rh;
  *air_temp_c = t;
  return MB_OK;
}
