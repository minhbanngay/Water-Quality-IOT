// Giao thức Serial Node B <-> Gateway: mỗi dòng một JSON, dòng bắt đầu '#' là log. Hợp đồng: docs/spec.md §4.
#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

#include "tank_protocol.h"

void serial_begin();
void serial_poll();  // đọc dòng: JSON {"t":"cmd",...} hoặc lệnh gõ tay (led 1, period 10000, status, k 1.0)
void serial_send_data(const DataPacket& p, uint32_t age_ms);
void serial_send_ack(const AckPacket& a);
void serial_send_status();

// Dùng chung cho Serial và web để hai nơi xuất cùng một định dạng.
void data_to_json(const DataPacket& p, uint32_t age_ms, JsonDocument& d);  // trường lỗi -> null
const char* cmd_name(uint8_t cmd);
bool cmd_from_name(const char* name, CmdCode* out);
const char* ack_result_name(uint8_t result);

#define LOG(fmt, ...) Serial.printf("# " fmt "\n", ##__VA_ARGS__)  // log phải bắt đầu bằng '#'
