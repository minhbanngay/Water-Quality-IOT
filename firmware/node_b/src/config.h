// Cấu hình Node B. Nguồn: docs/spec.md §3. Thông tin bí mật nằm trong secrets.h (không commit).
#pragma once
#include <stdint.h>

constexpr uint8_t PIN_STATUS_LED = 2;  // LED onboard
constexpr uint8_t FALLBACK_CHANNEL = 1;

#define FW_TITLE "tank-bridge"
#define FW_VERSION "1.0.0"
#define COREIOT_HOST "app.coreiot.io"
constexpr uint16_t COREIOT_PORT = 1883;

// MAC của Node A (YoloUNO). Điền sau khi chạy firmware P0 trên Node A.
constexpr uint8_t NODE_A_MAC[6] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
