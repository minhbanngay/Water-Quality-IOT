// Cấu hình Node B. Nguồn: docs/spec.md §3. Thông tin bí mật nằm trong secrets.h (không commit).
#pragma once
#include <stdint.h>

constexpr uint8_t PIN_STATUS_LED = 2;  // LED onboard
constexpr uint8_t FALLBACK_CHANNEL = 1;  // kênh ESP-NOW khi không có router

#define FW_TITLE "tank-bridge"
#ifndef FW_VERSION  // env:node_b_ota đặt lại bằng build_flags
#define FW_VERSION "1.0.0"
#endif
#define COREIOT_HOST "app.coreiot.io"
constexpr uint16_t COREIOT_PORT = 1883;

// MAC STA của Node A (YoloUNO), đọc từ firmware P0: 80:B5:4E:DE:EE:0C
constexpr uint8_t NODE_A_MAC[6] = {0x80, 0xB5, 0x4E, 0xDE, 0xEE, 0x0C};
