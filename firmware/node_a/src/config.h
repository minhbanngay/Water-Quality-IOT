// Cấu hình chân và tham số Node A. Nguồn: docs/context.md §6, docs/spec.md §2.
#pragma once
#include <stdint.h>

constexpr uint8_t PIN_TDS = 1;         // A0 = GPIO1 = ADC1_CH0 (ADC1 không xung đột Wi-Fi)
constexpr uint8_t PIN_DS18B20 = 5;     // D2 = GPIO5
constexpr int8_t PIN_RS485_TX = 17;    // D8 -> RXD của MKE-M20
constexpr int8_t PIN_RS485_RX = 18;    // D9 <- TXD của MKE-M20
constexpr uint8_t PIN_RGB_LED = 45;   // NeoPixel onboard, dùng làm LED điều khiển

constexpr uint8_t SHT40_ADDR = 1;
constexpr uint32_t SHT40_BAUD = 4800;

constexpr uint32_t DEFAULT_PERIOD_MS = 5000;
constexpr uint32_t MIN_PERIOD_MS = 2000;
constexpr uint32_t MAX_PERIOD_MS = 60000;

// MAC của Node B (ESP32 DevKit). Điền sau khi chạy firmware P0 trên Node B.
constexpr uint8_t NODE_B_MAC[6] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
