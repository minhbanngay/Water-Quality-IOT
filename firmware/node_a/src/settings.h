// Cấu hình bền vững trong NVS (Preferences). Hợp đồng: docs/spec.md §2.
#pragma once
#include <stdint.h>

struct Settings {
  uint32_t period_ms;
  float tds_k;
  uint8_t espnow_channel;
};

void settings_load(Settings* s);  // dùng giá trị mặc định nếu NVS trống hoặc giá trị không hợp lệ
bool settings_save(const Settings& s);
