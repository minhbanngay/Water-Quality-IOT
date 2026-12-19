// Cấu hình chân và tham số Node A. Nguồn: docs/context.md §6, docs/spec.md §2.
#pragma once
#include <stdint.h>

constexpr uint8_t PIN_TDS = 1;         // A0 = GPIO1 = ADC1_CH0 (ADC1 không xung đột Wi-Fi)
constexpr uint8_t PIN_DS18B20 = 38;    // D11 = GPIO38
constexpr int PIN_I2C_SDA = 11;        // SDA của YoloUNO (cổng I2C) -> DHT20
constexpr int PIN_I2C_SCL = 12;        // SCL của YoloUNO
constexpr uint8_t PIN_RGB_LED = 45;   // NeoPixel onboard, dùng làm LED điều khiển

// Khi true: DS18B20 lỗi thì gửi nhiệt độ nước mô phỏng, có bit ST_WATER_SIM đánh dấu (REQ-A8).
// Đang tắt (19/12): số đo trong báo cáo phải là số thật, cảm biến lỗi thì báo lỗi (ST_DS18B20_ERR).
constexpr bool SIM_WATER_TEMP_ON_FAIL = false;

constexpr uint32_t LINK_FAIL_BEFORE_SCAN = 5;   // REQ-A5
constexpr uint32_t SCAN_RETRY_MS = 30000;      // không có Node B thì 30 s mới dò lại

constexpr uint32_t DEFAULT_PERIOD_MS = 5000;
constexpr uint32_t MIN_PERIOD_MS = 2000;
constexpr uint32_t MAX_PERIOD_MS = 60000;

// MAC STA của Node B (ESP32 DevKit), đọc từ firmware P0: 40:2B:D6:45:94:30
constexpr uint8_t NODE_B_MAC[6] = {0x40, 0x2B, 0xD6, 0x45, 0x94, 0x30};
