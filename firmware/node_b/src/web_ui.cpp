#include "web_ui.h"

#include <ArduinoJson.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <WiFi.h>

#include "config.h"
#include "espnow_bridge.h"
#include "ota_client.h"
#include "serial_link.h"
#include "web_page.h"
#include "wifi_manager.h"

static WebServer s_server(80);
static bool s_mdns = false;

// Lệnh do web phát: giữ 8 lệnh gần nhất để trình duyệt hỏi kết quả qua /api/ack.
// Vì sao không chờ ACK ngay trong handler: WebServer đồng bộ, chờ ở đây sẽ chặn cả loop() (REQ-B4).
struct WebCmd {
  uint16_t id;  // 0 = ô trống
  uint8_t cmd;
  bool done;
  const char* result;
  double value;
};
static WebCmd s_cmds[8];
static uint8_t s_slot = 0;
static uint16_t s_next_id = 32768;  // web dùng 32768..65535, Gateway 1..32767 (REQ-B2); web_begin chọn điểm đầu ngẫu nhiên

static WebCmd* findCmd(uint16_t id) {
  for (auto& c : s_cmds)
    if (id != 0 && c.id == id) return &c;
  return nullptr;
}

static void sendJson(int code, const JsonDocument& d) {
  String out;
  serializeJson(d, out);
  s_server.send(code, "application/json", out);
}

static void handleRoot() {
  s_server.sendHeader("Cache-Control", "no-cache");
  s_server.send_P(200, "text/html; charset=utf-8", WEB_PAGE);
}

static void handleData() {
  JsonDocument d;
  DataPacket p;
  uint32_t age;
  bool has = bridge_get_latest(&p, &age);
  d["has_data"] = has;
  if (has) data_to_json(p, age, d);  // cùng định dạng với dòng Serial "data"
  bool wifi = wifi_connected();
  d["node_a_online"] = bridge_node_a_online();
  d["wifi"] = wifi;
  OtaStatus ota = ota_status();
  d["mqtt"] = ota.mqtt;
  d["ota_state"] = ota.state;
  d["ota_pct"] = ota.progress;
  d["ch"] = wifi_channel();
  d["fw"] = FW_VERSION;
  d["rssi"] = wifi ? WiFi.RSSI() : 0;
  BridgeStats s = bridge_stats();
  d["rx_ok"] = s.rx_ok;
  d["seq_gaps"] = s.seq_gaps;
  sendJson(200, d);
}

static void handleCmd() {
  JsonDocument in;
  CmdCode cmd;
  if (!s_server.hasArg("plain") || deserializeJson(in, s_server.arg("plain")) ||
      !cmd_from_name(in["cmd"] | "", &cmd)) {
    JsonDocument e;
    e["error"] = "bad_request";
    sendJson(400, e);
    return;
  }
  double v = in["value"] | 0.0;
  int32_t arg = (cmd == CMD_SET_TDS_K) ? int32_t(lround(v * 1000)) : int32_t(lround(v));  // k gửi dạng x1000 (REQ-P3)

  uint16_t id = s_next_id;
  s_next_id = (s_next_id == 65535) ? 32768 : s_next_id + 1;
  WebCmd& c = s_cmds[s_slot];
  s_slot = (s_slot + 1) % 8;
  c = {id, uint8_t(cmd), false, "pending", 0};
  LOG("web %s %.3f -> cmd_id %u", cmd_name(cmd), v, id);
  if (!bridge_send_cmd(id, cmd, arg)) {  // không tới được Node A: báo ngay, khỏi chờ
    c.done = true;
    c.result = "send_failed";
  }
  JsonDocument d;
  d["cmd_id"] = id;
  sendJson(200, d);
}

static void handleAck() {
  WebCmd* c = findCmd(uint16_t(s_server.arg("id").toInt()));
  JsonDocument d;
  if (!c) {
    d["done"] = false;
    d["result"] = "unknown_id";
  } else {
    d["done"] = c->done;
    d["result"] = c->result;
    d["cmd"] = cmd_name(c->cmd);
    d["value"] = c->value;
  }
  sendJson(200, d);
}

void web_begin() {
  // Điểm đầu ngẫu nhiên: Node A bỏ qua lệnh trùng id với lệnh trước, nên sau khi Node B khởi động lại
  // id đầu tiên không được trùng id cuối của phiên trước (REQ-B2).
  s_next_id = 32768 + (esp_random() % 32768);
  s_server.on("/", HTTP_GET, handleRoot);
  s_server.on("/api/data", HTTP_GET, handleData);
  s_server.on("/api/cmd", HTTP_POST, handleCmd);
  s_server.on("/api/ack", HTTP_GET, handleAck);
  s_server.onNotFound([] { s_server.send(404, "text/plain", "not found"); });
  s_server.begin();
  LOG("Web on port 80%s", wifi_connected() ? "" : " (no WiFi yet: unreachable until connected)");
}

void web_loop() {
  s_server.handleClient();
  // mDNS chỉ chạy được khi đã có IP; Wi-Fi có thể nối muộn nên thử lại định kỳ.
  static uint32_t last_try = 0;
  if (!s_mdns && wifi_connected() && millis() - last_try > 5000) {
    last_try = millis();
    s_mdns = MDNS.begin("tank-bridge");
    if (s_mdns) {
      MDNS.addService("http", "tcp", 80);
      LOG("Web: http://tank-bridge.local  or  http://%s", WiFi.localIP().toString().c_str());
    }
  }
}

void web_on_ack(const AckPacket& a) {
  WebCmd* c = findCmd(a.cmd_id);
  if (!c) return;  // lệnh đã bị đẩy khỏi bộ đệm 8 ô
  c->done = true;
  c->result = ack_result_name(a.result);
  c->value = (a.cmd == CMD_SET_TDS_K) ? a.value / 1000.0 : double(a.value);
}
