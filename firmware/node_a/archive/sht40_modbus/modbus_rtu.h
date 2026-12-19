// Modbus RTU master tối giản (chỉ FC03), tự viết để giải thích được T02. Hợp đồng: docs/spec.md §2.
#pragma once
#include <Arduino.h>

enum ModbusResult { MB_OK, MB_TIMEOUT, MB_CRC_ERR, MB_EXCEPTION, MB_BAD_FRAME };

void modbus_begin(HardwareSerial& port, uint32_t baud, int8_t rx_pin, int8_t tx_pin);
ModbusResult modbus_read_holding(uint8_t addr, uint16_t start_reg, uint16_t count, uint16_t* out,
                                 uint32_t timeout_ms = 200);
const char* modbus_result_str(ModbusResult r);
void modbus_set_trace(bool on);  // in khung TX/RX dạng hex ra Serial (minh chứng T02)
