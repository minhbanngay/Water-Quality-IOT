#include "serial_link.h"

#include <ArduinoJson.h>
#include <stdlib.h>
#include <string.h>

#include "config.h"
#include "espnow_bridge.h"
#include "ota_client.h"
#include "wifi_manager.h"

static char s_line[192];
static size_t s_len = 0;
static uint16_t s_manual_id = 32000;  // lệnh gõ tay: cmd_id 32000..32767 (REQ-S3)

const char* cmd_name(uint8_t cmd) {
  switch (cmd) {
    case CMD_SET_PERIOD: return "set_period";
    case CMD_GET_STATUS: return "get_status";
    case CMD_SET_LED: return "set_led";
    case CMD_SET_TDS_K: return "set_tds_k";
  }
  return "unknown";
}

bool cmd_from_name(const char* name, CmdCode* out) {
  if (!name) return false;
  if (!strcmp(name, "set_period")) *out = CMD_SET_PERIOD;
  else if (!strcmp(name, "get_status")) *out = CMD_GET_STATUS;
  else if (!strcmp(name, "set_led")) *out = CMD_SET_LED;
  else if (!strcmp(name, "set_tds_k")) *out = CMD_SET_TDS_K;
  else return false;
  return true;
}

const char* ack_result_name(uint8_t r) {
  switch (r) {
    case ACK_OK: return "ok";
    case ACK_BAD_ARG: return "bad_arg";
    case ACK_UNKNOWN_CMD: return "unknown_cmd";
    case ACK_BUSY: return "busy";
  }
  return "unknown";
}

// Phản hồi tức thời do chính Node B sinh ra (không chờ Node A).
static void sendLocalAck(uint32_t id, const char* cmd, const char* result) {
  JsonDocument d;
  d["t"] = "ack";
  d["id"] = id;
  d["cmd"] = cmd;
  d["result"] = result;
  serializeJson(d, Serial);
  Serial.println();
}

// value: số thực từ người dùng; set_tds_k gửi xuống dạng k x 1000 (REQ-P3).
static void dispatch(uint32_t id, CmdCode cmd, double value) {
  int32_t arg = (cmd == CMD_SET_TDS_K) ? int32_t(lround(value * 1000)) : int32_t(lround(value));
  if (!bridge_send_cmd(uint16_t(id), cmd, arg)) sendLocalAck(id, cmd_name(cmd), "send_failed");
  // Thành công ở tầng MAC: ACK ứng dụng sẽ đến qua bridge_poll_ack -> serial_send_ack.
}

static void handleJson(const char* line) {
  JsonDocument d;
  if (deserializeJson(d, line) != DeserializationError::Ok || strcmp(d["t"] | "", "cmd") != 0) {
    LOG("bad JSON line ignored");
    return;
  }
  uint32_t id = d["id"] | 0;
  const char* name = d["cmd"] | "";
  CmdCode cmd;
  if (id == 0 || id > 65535 || !cmd_from_name(name, &cmd)) {
    sendLocalAck(id, name, "bad_request");
    return;
  }
  dispatch(id, cmd, d["value"] | 0.0);
}

static void handleManual(char* line) {
  char* word = strtok(line, " \t");
  char* arg = strtok(nullptr, " \t");
  if (!word) return;
  CmdCode cmd;
  if (!strcmp(word, "led")) cmd = CMD_SET_LED;
  else if (!strcmp(word, "period")) cmd = CMD_SET_PERIOD;
  else if (!strcmp(word, "status")) cmd = CMD_GET_STATUS;
  else if (!strcmp(word, "k")) cmd = CMD_SET_TDS_K;
  else {
    LOG("unknown manual command '%s' (use: led 0|1, period <ms>, status, k <factor>)", word);
    return;
  }
  uint16_t id = s_manual_id;
  s_manual_id = (s_manual_id >= 32767) ? 32000 : s_manual_id + 1;
  LOG("manual %s -> cmd_id %u", word, id);
  dispatch(id, cmd, arg ? atof(arg) : 0.0);
}

void serial_begin() {
  Serial.begin(115200);
  s_manual_id = 32000 + (esp_random() % 768);  // điểm đầu ngẫu nhiên, lý do như REQ-B2
}

void serial_poll() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\r') continue;
    if (c != '\n') {
      if (s_len < sizeof(s_line) - 1) s_line[s_len++] = c;  // dòng quá dài: cắt bớt, JSON sẽ báo lỗi
      continue;
    }
    s_line[s_len] = '\0';
    s_len = 0;
    if (s_line[0] == '{') handleJson(s_line);
    else if (s_line[0] && s_line[0] != '#') handleManual(s_line);
  }
}

void data_to_json(const DataPacket& p, uint32_t age_ms, JsonDocument& d) {
  d["seq"] = p.seq;
  d["up"] = p.uptime_ms;
  d["age"] = age_ms;
  // Trường lỗi -> null, không phải 0 (REQ-S1).
  if (p.status & ST_DS18B20_ERR) d["water_temperature_c"] = nullptr;
  else d["water_temperature_c"] = p.water_temp_c100 / 100.0;
  if (p.status & ST_TDS_ERR) d["tds_ppm"] = nullptr;
  else d["tds_ppm"] = p.tds_ppm_x10 / 10.0;
  d["tds_mv"] = p.tds_mv;
  if (proto_air_valid(p.status)) {
    d["air_temperature_c"] = p.air_temp_c10 / 10.0;
    d["air_humidity_pct"] = p.air_rh_x10 / 10.0;
  } else {  // DHT20 lỗi
    d["air_temperature_c"] = nullptr;
    d["air_humidity_pct"] = nullptr;
  }
  d["status"] = p.status;
  d["led"] = p.led;
  d["period_ms"] = p.period_ms;
}

void serial_send_data(const DataPacket& p, uint32_t age_ms) {
  JsonDocument d;
  d["t"] = "data";
  data_to_json(p, age_ms, d);
  serializeJson(d, Serial);
  Serial.println();
}

void serial_send_ack(const AckPacket& a) {
  JsonDocument d;
  d["t"] = "ack";
  d["id"] = a.cmd_id;
  d["cmd"] = cmd_name(a.cmd);
  d["result"] = ack_result_name(a.result);
  if (a.cmd == CMD_SET_TDS_K) d["value"] = a.value / 1000.0;
  else d["value"] = a.value;
  serializeJson(d, Serial);
  Serial.println();
}

void serial_send_status() {
  BridgeStats s = bridge_stats();
  JsonDocument d;
  d["t"] = "status";
  d["fw"] = FW_VERSION;
  d["node_a_online"] = bridge_node_a_online();
  d["wifi"] = wifi_connected();
  d["mqtt"] = ota_status().mqtt;
  d["ch"] = wifi_channel();
  d["rx_ok"] = s.rx_ok;
  d["rx_bad"] = s.rx_bad;
  d["seq_gaps"] = s.seq_gaps;
  d["tx_fail"] = s.tx_fail;
  serializeJson(d, Serial);
  Serial.println();
}
