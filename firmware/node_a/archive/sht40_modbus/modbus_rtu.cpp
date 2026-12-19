#include "modbus_rtu.h"

#include <string.h>

#include "tank_protocol.h"  // crc16_modbus

static HardwareSerial* s_port = nullptr;
static bool s_trace = false;

static constexpr uint16_t MAX_REGS = 16;
static constexpr size_t REQ_LEN = 8;

static void traceFrame(const char* dir, const uint8_t* buf, size_t n) {
  if (!s_trace) return;
  Serial.printf("  MB %s:", dir);
  for (size_t i = 0; i < n; ++i) Serial.printf(" %02X", buf[i]);
  Serial.println();
}

void modbus_begin(HardwareSerial& port, uint32_t baud, int8_t rx_pin, int8_t tx_pin) {
  s_port = &port;
  // SHT40: 8 bit dữ liệu, không parity, 1 stop bit (8N1) theo tài liệu hshop.
  port.begin(baud, SERIAL_8N1, rx_pin, tx_pin);
}

void modbus_set_trace(bool on) { s_trace = on; }

ModbusResult modbus_read_holding(uint8_t addr, uint16_t start_reg, uint16_t count, uint16_t* out,
                                 uint32_t timeout_ms) {
  if (!s_port || count == 0 || count > MAX_REGS) return MB_BAD_FRAME;

  // Khung yêu cầu FC03: [addr][03][reg hi][reg lo][count hi][count lo][crc lo][crc hi]
  uint8_t req[REQ_LEN] = {addr, 0x03, uint8_t(start_reg >> 8), uint8_t(start_reg & 0xFF),
                          uint8_t(count >> 8), uint8_t(count & 0xFF), 0, 0};
  uint16_t crc = crc16_modbus(req, 6);
  req[6] = crc & 0xFF;
  req[7] = crc >> 8;

  while (s_port->available()) s_port->read();  // bỏ byte rác còn sót từ lần trước
  s_port->write(req, REQ_LEN);
  s_port->flush();  // chờ gửi hết; MKE-M20 tự đổi hướng nên không cần chân DE/RE
  traceFrame("TX", req, REQ_LEN);

  // Phản hồi bình thường: [addr][03][byte count][data...][crc lo][crc hi] = 5 + 2*count byte.
  // Phản hồi lỗi:          [addr][83][exception code][crc lo][crc hi]       = 5 byte.
  // Một số module RS485 trả lại chính khung vừa gửi (echo): nhận diện và bỏ 8 byte đầu.
  const size_t normal_len = 5 + 2 * count;
  uint8_t resp[REQ_LEN + 5 + 2 * MAX_REGS];
  size_t n = 0;
  size_t target = normal_len;
  bool echo = false;
  uint32_t t0 = millis();
  while (n < target && millis() - t0 < timeout_ms) {
    if (!s_port->available()) {
      yield();
      continue;
    }
    resp[n++] = s_port->read();
    if (n == 3 && memcmp(resp, req, 3) == 0) {  // byte 3 của yêu cầu (reg hi) khác byte count của phản hồi
      echo = true;
      target = REQ_LEN + normal_len;
    }
    size_t base = echo ? REQ_LEN : 0;
    if (n == base + 2 && resp[base + 1] == 0x83) target = base + 5;  // khung exception ngắn hơn
  }

  if (echo) {
    traceFrame("ECHO", resp, n < REQ_LEN ? n : REQ_LEN);
    if (n < REQ_LEN) return MB_TIMEOUT;
    memmove(resp, resp + REQ_LEN, n - REQ_LEN);
    n -= REQ_LEN;
  }
  traceFrame("RX", resp, n);

  if (n == 0) return MB_TIMEOUT;
  if (n < 5) return MB_BAD_FRAME;
  uint16_t rx_crc = resp[n - 2] | (uint16_t(resp[n - 1]) << 8);
  if (crc16_modbus(resp, n - 2) != rx_crc) return MB_CRC_ERR;
  if (resp[0] != addr) return MB_BAD_FRAME;
  if (resp[1] == 0x83) return MB_EXCEPTION;
  if (resp[1] != 0x03 || resp[2] != 2 * count || n != normal_len) return MB_BAD_FRAME;

  for (uint16_t i = 0; i < count; ++i) {
    out[i] = (uint16_t(resp[3 + 2 * i]) << 8) | resp[4 + 2 * i];  // Modbus gửi byte cao trước
  }
  return MB_OK;
}

const char* modbus_result_str(ModbusResult r) {
  switch (r) {
    case MB_OK: return "OK";
    case MB_TIMEOUT: return "TIMEOUT";
    case MB_CRC_ERR: return "CRC_ERR";
    case MB_EXCEPTION: return "EXCEPTION";
    case MB_BAD_FRAME: return "BAD_FRAME";
  }
  return "?";
}
