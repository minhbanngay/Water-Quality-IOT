#include "wifi_manager.h"

#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <string.h>

#include "config.h"
#include "serial_link.h"  // LOG

static bool s_configured = false;
static bool s_was_connected = false;
static uint8_t s_last_channel = 0;
static const char* s_ssid = nullptr;
static const char* s_pass = nullptr;
// Chế độ dự phòng (khởi động mà không vào được router): thử lại định kỳ. Mỗi lần thử, radio quét
// các kênh vài giây nên ESP-NOW rớt vài gói; vì vậy chỉ thử mỗi 60 s, mỗi lần tối đa 15 s.
static bool s_fallback = false;
static bool s_trying = false;
static uint32_t s_try_ms = 0;
constexpr uint32_t RETRY_EVERY_MS = 60000, RETRY_WINDOW_MS = 15000;

static uint8_t currentChannel() {
  uint8_t ch = 0;
  wifi_second_chan_t second;
  esp_wifi_get_channel(&ch, &second);
  return ch;
}

static void enterFallback() {
  WiFi.disconnect(false, false);
  esp_wifi_set_promiscuous(true);
  esp_wifi_set_channel(FALLBACK_CHANNEL, WIFI_SECOND_CHAN_NONE);
  esp_wifi_set_promiscuous(false);
  s_last_channel = FALLBACK_CHANNEL;
  s_fallback = true;
}

bool wifi_begin(const char* ssid, const char* pass, uint32_t timeout_ms) {
  s_ssid = ssid;
  s_pass = pass;
  WiFi.mode(WIFI_STA);
  // Modem-sleep tắt radio giữa các beacon -> rớt gói ESP-NOW. Node B cắm USB nên không cần tiết kiệm điện.
  WiFi.setSleep(false);
  s_configured = ssid && ssid[0] && strcmp(ssid, "your-wifi") != 0;
  if (s_configured) {
    WiFi.setAutoReconnect(true);
    WiFi.begin(ssid, pass);
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - t0 < timeout_ms) delay(100);
  }
  if (WiFi.status() == WL_CONNECTED) {
    s_was_connected = true;
    s_last_channel = currentChannel();
    LOG("WiFi connected, IP %s, channel %u", WiFi.localIP().toString().c_str(), s_last_channel);
    return true;
  }
  // Không có router: tự đặt kênh dự phòng. Node A sẽ dò ra kênh này.
  enterFallback();
  s_try_ms = millis();
  LOG("WiFi %s, running ESP-NOW only on channel %u", s_configured ? "connect FAILED" : "not configured",
      FALLBACK_CHANNEL);
  return false;
}

bool wifi_connected() { return WiFi.status() == WL_CONNECTED; }

uint8_t wifi_channel() { return currentChannel(); }

void wifi_loop() {
  static uint32_t last = 0;
  if (millis() - last < 1000) return;
  last = millis();
  bool now_connected = wifi_connected();
  if (s_configured && s_fallback) {
    if (now_connected) {
      s_fallback = s_trying = false;
    } else if (!s_trying && millis() - s_try_ms >= RETRY_EVERY_MS) {
      LOG("WiFi retry (fallback mode)");
      WiFi.begin(s_ssid, s_pass);
      s_trying = true;
      s_try_ms = millis();
    } else if (s_trying && millis() - s_try_ms >= RETRY_WINDOW_MS) {
      LOG("WiFi retry failed, back to channel %u", FALLBACK_CHANNEL);
      enterFallback();
      s_trying = false;
      s_try_ms = millis();
    }
  }
  if (now_connected != s_was_connected) {
    LOG("WiFi %s", now_connected ? "reconnected" : "lost (auto-reconnect on)");
    s_was_connected = now_connected;
  }
  uint8_t ch = currentChannel();
  if (ch != s_last_channel) {
    // Router đổi kênh thì ESP-NOW cũng đổi theo; Node A sẽ mất vài gói rồi tự dò lại (REQ-A5).
    LOG("Channel changed %u -> %u", s_last_channel, ch);
    s_last_channel = ch;
  }
}
