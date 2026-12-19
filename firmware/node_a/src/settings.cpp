#include "settings.h"

#include <Preferences.h>

#include "config.h"

static constexpr const char* NS = "tank";

void settings_load(Settings* s) {
  Preferences p;
  p.begin(NS, true);  // chỉ đọc
  s->period_ms = p.getUInt("period", DEFAULT_PERIOD_MS);
  s->tds_k = p.getFloat("tds_k", 1.0f);
  s->espnow_channel = p.getUChar("ch", 1);
  p.end();
  // Không tin tuyệt đối dữ liệu trong flash: kẹp về giá trị hợp lệ.
  if (s->period_ms < MIN_PERIOD_MS || s->period_ms > MAX_PERIOD_MS) s->period_ms = DEFAULT_PERIOD_MS;
  if (!(s->tds_k > 0.2f && s->tds_k < 5.0f)) s->tds_k = 1.0f;
  if (s->espnow_channel < 1 || s->espnow_channel > 13) s->espnow_channel = 1;
}

bool settings_save(const Settings& s) {
  Preferences p;
  if (!p.begin(NS, false)) return false;
  bool ok = p.putUInt("period", s.period_ms) > 0;
  ok &= p.putFloat("tds_k", s.tds_k) > 0;
  ok &= p.putUChar("ch", s.espnow_channel) > 0;
  p.end();
  return ok;
}
