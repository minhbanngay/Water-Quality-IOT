// Wi-Fi STA của Node B. Kênh router quyết định kênh ESP-NOW. Hợp đồng: docs/spec.md §3.
#pragma once
#include <stdint.h>

bool wifi_begin(const char* ssid, const char* pass, uint32_t timeout_ms);  // false -> chạy không Wi-Fi ở FALLBACK_CHANNEL
bool wifi_connected();
uint8_t wifi_channel();
void wifi_loop();  // log khi mất/kết nối lại hoặc khi kênh đổi
