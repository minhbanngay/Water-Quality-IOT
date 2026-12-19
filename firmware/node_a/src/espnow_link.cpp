#include "espnow_link.h"

#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <esp_wifi.h>
#include <string.h>

static uint8_t s_peer[6];
static uint8_t s_channel = 1;
static DataPacket s_last_data{};
static bool s_have_data = false;

// Biến được callback (chạy trong task Wi-Fi) ghi, loop() đọc -> volatile.
static volatile bool s_send_done = true;
static volatile bool s_last_ok = true;
static volatile uint32_t s_consec_fail = 0;

// Hàng đợi vòng nhỏ cho lệnh. Callback chỉ chép gói vào đây, việc xử lý nằm trong loop() (REQ-A6).
static constexpr uint8_t QSIZE = 4;
static CmdPacket s_queue[QSIZE];
static volatile uint8_t s_head = 0, s_tail = 0;
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

static void onSent(const uint8_t* mac, esp_now_send_status_t status) {
  bool ok = (status == ESP_NOW_SEND_SUCCESS);  // SUCCESS = Node B đã trả MAC-ACK trên kênh này
  s_last_ok = ok;
  s_consec_fail = ok ? 0 : s_consec_fail + 1;
  s_send_done = true;
}

static void onRecv(const uint8_t* mac, const uint8_t* data, int len) {
  if (memcmp(mac, s_peer, 6) != 0) return;  // chỉ nhận lệnh từ đúng Node B
  if (len != sizeof(CmdPacket) || !proto_check(data, len, MSG_CMD)) return;
  portENTER_CRITICAL(&s_mux);
  uint8_t next = (s_head + 1) % QSIZE;
  if (next != s_tail) {  // đầy thì bỏ gói mới; Node B/Gateway sẽ thấy timeout và gửi lại
    memcpy(&s_queue[s_head], data, sizeof(CmdPacket));
    s_head = next;
  }
  portEXIT_CRITICAL(&s_mux);
}

static void setChannel(uint8_t ch) {
  // Node A không nối router nên được tự đặt kênh. Bật/tắt promiscuous để driver chấp nhận đổi kênh.
  esp_wifi_set_promiscuous(true);
  esp_wifi_set_channel(ch, WIFI_SECOND_CHAN_NONE);
  esp_wifi_set_promiscuous(false);
  s_channel = ch;
}

bool link_begin(const uint8_t peer_mac[6], uint8_t channel_hint) {
  memcpy(s_peer, peer_mac, 6);
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  setChannel(channel_hint >= 1 && channel_hint <= 13 ? channel_hint : 1);
  if (esp_now_init() != ESP_OK) return false;
  esp_now_register_send_cb(onSent);
  esp_now_register_recv_cb(onRecv);
  esp_now_peer_info_t peer{};
  memcpy(peer.peer_addr, s_peer, 6);
  peer.channel = 0;  // 0 = dùng kênh hiện tại của radio, nên đổi kênh không cần thêm lại peer
  peer.ifidx = WIFI_IF_STA;
  peer.encrypt = false;
  return esp_now_add_peer(&peer) == ESP_OK;
}

bool link_send_data(DataPacket* pkt) {
  bool prev_ok = s_last_ok;
  proto_seal(pkt, sizeof(*pkt));
  s_last_data = *pkt;
  s_have_data = true;
  s_send_done = false;
  if (esp_now_send(s_peer, reinterpret_cast<uint8_t*>(pkt), sizeof(*pkt)) != ESP_OK) {
    s_send_done = true;
    s_last_ok = false;
    s_consec_fail = s_consec_fail + 1;
  }
  return prev_ok;
}

bool link_poll_command(CmdPacket* out) {
  bool got = false;
  portENTER_CRITICAL(&s_mux);
  if (s_tail != s_head) {
    *out = s_queue[s_tail];
    s_tail = (s_tail + 1) % QSIZE;
    got = true;
  }
  portEXIT_CRITICAL(&s_mux);
  return got;
}

bool link_send_ack(AckPacket* ack) {
  proto_seal(ack, sizeof(*ack));
  return esp_now_send(s_peer, reinterpret_cast<uint8_t*>(ack), sizeof(*ack)) == ESP_OK;
}

uint8_t link_scan_channel() {
  if (!s_have_data) return 0;
  // Các kênh 2,4 GHz chồng lấn: đặt gần nhau thì Node B ở kênh 6 vẫn trả MAC-ACK cho gói gửi ở kênh 5 và 7.
  // Vì vậy quét đủ 13 kênh, lấy dải kênh thành công dài nhất rồi chọn kênh giữa dải (= kênh thật của Node B).
  const uint8_t old_channel = s_channel;  // setChannel() trong vòng quét ghi đè s_channel
  bool ok[14] = {false};
  for (uint8_t ch = 1; ch <= 13; ++ch) {
    setChannel(ch);
    s_send_done = false;
    if (esp_now_send(s_peer, reinterpret_cast<uint8_t*>(&s_last_data), sizeof(s_last_data)) != ESP_OK) continue;
    uint32_t t0 = millis();
    while (!s_send_done && millis() - t0 < 40) delay(1);  // MAC-ACK thường về trong vài ms
    ok[ch] = s_send_done && s_last_ok;
  }
  uint8_t best_start = 0, best_len = 0;
  for (uint8_t ch = 1; ch <= 13;) {
    if (!ok[ch]) { ++ch; continue; }
    uint8_t start = ch;
    while (ch <= 13 && ok[ch]) ++ch;
    if (ch - start > best_len) { best_len = ch - start; best_start = start; }
  }
  uint8_t chosen = best_len ? best_start + (best_len - 1) / 2 : 0;
  // Không nghe được ai: về kênh cũ, vì có thể chỉ mất chiều xuống còn Node B vẫn nhận được dữ liệu.
  setChannel(chosen ? chosen : old_channel);
  s_consec_fail = 0;  // bắt đầu đếm lại trên kênh mới
  return chosen;
}

uint8_t link_channel() { return s_channel; }

void link_set_channel(uint8_t ch) {
  if (ch < 1 || ch > 13) return;
  setChannel(ch);
  s_consec_fail = 0;
}

uint32_t link_fail_count() { return s_consec_fail; }
