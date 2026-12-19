// OTA qua CoreIOT (T14): Node B là device "tank-bridge", tải firmware theo giao thức MQTT của ThingsBoard.
// Hợp đồng: docs/spec.md §3, REQ-B4, REQ-B5.
#pragma once
#include <stdint.h>

struct OtaStatus {
  bool mqtt;
  const char* state;  // "IDLE" hoặc fw_state gần nhất
  uint8_t progress;   // 0–100
};

bool ota_begin(const char* token);
void ota_loop();  // in log do task gửi ra, khởi động lại khi cập nhật xong
OtaStatus ota_status();
