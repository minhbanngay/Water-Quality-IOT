#include "credentials.h"

#include <Arduino.h>
#include <Preferences.h>

#include "serial_link.h"  // LOG

// File .bin của bản OTA được tải lên CoreIOT, nên không được chứa mật khẩu hay token.
// Bản nạp qua USB chép chúng từ secrets.h vào NVS; NVS là phân vùng riêng, OTA không ghi đè.
#ifndef OTA_IMAGE
#include "secrets.h"
#endif

static Credentials s_creds;

const Credentials& creds_load() {
  Preferences nvs;
  nvs.begin("creds", false);
#ifndef OTA_IMAGE
  // Chỉ ghi khi khác, để không mòn flash mỗi lần khởi động.
  if (nvs.getString("ssid") != WIFI_SSID) nvs.putString("ssid", WIFI_SSID);
  if (nvs.getString("pass") != WIFI_PASS) nvs.putString("pass", WIFI_PASS);
  if (nvs.getString("token") != BRIDGE_TOKEN) nvs.putString("token", BRIDGE_TOKEN);
#endif
  strlcpy(s_creds.ssid, nvs.getString("ssid").c_str(), sizeof(s_creds.ssid));
  strlcpy(s_creds.pass, nvs.getString("pass").c_str(), sizeof(s_creds.pass));
  strlcpy(s_creds.token, nvs.getString("token").c_str(), sizeof(s_creds.token));
  nvs.end();
  LOG("Credentials: wifi %s, token %s", s_creds.ssid[0] ? "set" : "EMPTY", s_creds.token[0] ? "set" : "EMPTY");
  return s_creds;
}
