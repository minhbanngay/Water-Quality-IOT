#include "espnow_bridge.h"

#include <Arduino.h>
#include <WiFi.h>
#include <esp_now.h>
#include <string.h>

#include "config.h"

static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

// Dữ liệu mới nhất (callback ghi, loop đọc; chép dưới khóa để không đọc nửa gói).
static DataPacket s_latest{};
static bool s_have_latest = false;
static uint32_t s_latest_rx_ms = 0;
static bool s_have_seq = false;
static uint16_t s_last_seq = 0;

static BridgeStats s_stats{};

static constexpr uint8_t QSIZE = 4;
static AckPacket s_acks[QSIZE];
static volatile uint8_t s_head = 0, s_tail = 0;

static volatile bool s_send_done = true;
static volatile bool s_send_ok = false;

static void onSent(const uint8_t* mac, esp_now_send_status_t status) {
  s_send_ok = (status == ESP_NOW_SEND_SUCCESS);
  s_send_done = true;
}

static void onRecv(const uint8_t* mac, const uint8_t* data, int len) {
  if (memcmp(mac, NODE_A_MAC, 6) != 0) return;  // bỏ qua thiết bị lạ
  portENTER_CRITICAL(&s_mux);
  if (len == sizeof(DataPacket) && proto_check(data, len, MSG_DATA)) {
    const DataPacket* p = reinterpret_cast<const DataPacket*>(data);
    if (s_have_seq) {
      uint16_t diff = uint16_t(p->seq - s_last_seq);  // phép trừ uint16_t tự xử lý quay vòng 65535 -> 0
      // diff nhỏ = mất (diff-1) gói. diff lớn = Node A khởi động lại (seq về 0) -> không tính là mất.
      if (diff > 1 && diff < 1000) s_stats.seq_gaps += diff - 1;
    }
    s_last_seq = p->seq;
    s_have_seq = true;
    s_latest = *p;
    s_have_latest = true;
    s_latest_rx_ms = millis();
    s_stats.rx_ok++;
  } else if (len == sizeof(AckPacket) && proto_check(data, len, MSG_ACK)) {
    uint8_t next = (s_head + 1) % QSIZE;
    if (next != s_tail) {
      memcpy(&s_acks[s_head], data, sizeof(AckPacket));
      s_head = next;
    }
    s_stats.rx_ok++;
  } else {
    s_stats.rx_bad++;  // sai độ dài / version / type / CRC (REQ-P2)
  }
  portEXIT_CRITICAL(&s_mux);
}

bool bridge_begin() {
  if (esp_now_init() != ESP_OK) return false;
  esp_now_register_send_cb(onSent);
  esp_now_register_recv_cb(onRecv);
  esp_now_peer_info_t peer{};
  memcpy(peer.peer_addr, NODE_A_MAC, 6);
  peer.channel = 0;  // dùng kênh hiện tại (kênh router khi có Wi-Fi)
  peer.ifidx = WIFI_IF_STA;
  peer.encrypt = false;
  return esp_now_add_peer(&peer) == ESP_OK;
}

bool bridge_get_latest(DataPacket* out, uint32_t* age_ms) {
  portENTER_CRITICAL(&s_mux);
  bool have = s_have_latest;
  if (have) {
    *out = s_latest;
    if (age_ms) *age_ms = millis() - s_latest_rx_ms;
  }
  portEXIT_CRITICAL(&s_mux);
  return have;
}

bool bridge_node_a_online() {
  DataPacket p;
  uint32_t age;
  if (!bridge_get_latest(&p, &age)) return false;
  return age < 3 * p.period_ms;
}

bool bridge_send_cmd(uint16_t cmd_id, CmdCode cmd, int32_t arg) {
  CmdPacket c{};
  c.type = MSG_CMD;
  c.cmd_id = cmd_id;
  c.cmd = cmd;
  c.arg = arg;
  proto_seal(&c, sizeof(c));
  for (int attempt = 0; attempt < 3; ++attempt) {
    s_send_done = false;
    if (esp_now_send(NODE_A_MAC, reinterpret_cast<uint8_t*>(&c), sizeof(c)) == ESP_OK) {
      uint32_t t0 = millis();
      while (!s_send_done && millis() - t0 < 50) delay(1);
      if (s_send_done && s_send_ok) return true;  // Node A đã nhận ở tầng MAC; ACK ứng dụng về sau
    }
    portENTER_CRITICAL(&s_mux);
    s_stats.tx_fail++;
    portEXIT_CRITICAL(&s_mux);
  }
  return false;
}

bool bridge_poll_ack(AckPacket* out) {
  bool got = false;
  portENTER_CRITICAL(&s_mux);
  if (s_tail != s_head) {
    *out = s_acks[s_tail];
    s_tail = (s_tail + 1) % QSIZE;
    got = true;
  }
  portEXIT_CRITICAL(&s_mux);
  return got;
}

BridgeStats bridge_stats() {
  portENTER_CRITICAL(&s_mux);
  BridgeStats s = s_stats;
  portEXIT_CRITICAL(&s_mux);
  return s;
}
