#include "tank_protocol.h"

uint16_t crc16_modbus(const uint8_t* data, size_t len) {
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < len; ++i) {
    crc ^= data[i];
    for (int b = 0; b < 8; ++b) {
      // Bit thấp nhất bằng 1 thì dịch phải rồi XOR đa thức đảo 0xA001.
      crc = (crc & 1) ? (crc >> 1) ^ 0xA001 : (crc >> 1);
    }
  }
  return crc;
}

void proto_seal(void* pkt, size_t len) {
  uint8_t* p = static_cast<uint8_t*>(pkt);
  if (len < 4) return;
  p[0] = TANK_PROTO_VERSION;
  uint16_t crc = crc16_modbus(p, len - 2);
  p[len - 2] = crc & 0xFF;  // byte thấp trước, giống thứ tự CRC trong Modbus
  p[len - 1] = crc >> 8;
}

bool proto_check(const void* pkt, size_t len, MsgType expected) {
  const uint8_t* p = static_cast<const uint8_t*>(pkt);
  if (len < 4) return false;
  if (p[0] != TANK_PROTO_VERSION || p[1] != expected) return false;
  uint16_t crc = crc16_modbus(p, len - 2);
  return p[len - 2] == (crc & 0xFF) && p[len - 1] == (crc >> 8);
}
