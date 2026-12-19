// Node B — cầu nối: ESP-NOW (Node A) <-> USB Serial JSON (Gateway) + web local (T07) + OTA qua CoreIOT (T14).
#include <Arduino.h>

#include "config.h"
#include "credentials.h"
#include "espnow_bridge.h"
#include "ota_client.h"
#include "serial_link.h"
#include "web_ui.h"
#include "wifi_manager.h"

static uint16_t g_last_seq = 0;
static uint32_t g_last_up = 0;
static bool g_forwarded_any = false;

void setup() {
  serial_begin();
  pinMode(PIN_STATUS_LED, OUTPUT);
  delay(200);
  LOG("=== Node B (ESP32 bridge) fw " FW_VERSION " ===");
#ifdef OTA_TEST_CRASH
  abort();  // bản cố tình hỏng để thử quay lui (REQ-B5), chỉ có trong env:node_b_ota_crash
#endif
  const Credentials& cred = creds_load();
  wifi_begin(cred.ssid, cred.pass, 10000);
  bool ok = bridge_begin();
  LOG("ESP-NOW %s, channel %u. Manual commands: led 0|1, period <ms>, status, k <factor>", ok ? "ready" : "INIT FAILED",
      wifi_channel());
  web_begin();
  ota_begin(cred.token);
}

void loop() {
  serial_poll();
  wifi_loop();
  web_loop();
  ota_loop();

  // Gói dữ liệu mới -> đúng một dòng JSON (REQ-B1). Nhận diện gói mới bằng (seq, uptime).
  DataPacket p;
  uint32_t age;
  if (bridge_get_latest(&p, &age) && (!g_forwarded_any || p.seq != g_last_seq || p.uptime_ms != g_last_up)) {
    g_forwarded_any = true;
    g_last_seq = p.seq;
    g_last_up = p.uptime_ms;
    serial_send_data(p, age);
    digitalWrite(PIN_STATUS_LED, !digitalRead(PIN_STATUS_LED));  // nháy mỗi gói nhận được
  }

  // ACK từ Node A về đúng nơi phát lệnh: web dùng cmd_id >= 32768, còn lại là Gateway/gõ tay (REQ-B2).
  AckPacket a;
  while (bridge_poll_ack(&a)) {
    if (a.cmd_id >= 32768) web_on_ack(a);
    else serial_send_ack(a);
  }

  static uint32_t last_status = 0;
  if (millis() - last_status >= 10000) {
    last_status = millis();
    serial_send_status();
    // Báo kênh thật cho Node A (REQ-A5). Chỉ gửi khi đang nghe được Node A, để không chặn 150 ms vô ích.
    if (bridge_node_a_online()) bridge_send_cmd(0, CMD_SYNC_CHANNEL, wifi_channel());
  }
}
