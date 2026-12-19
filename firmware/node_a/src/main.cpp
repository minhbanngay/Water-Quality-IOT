// Node A — đọc cảm biến theo chu kỳ, gửi qua ESP-NOW, nhận lệnh và trả ACK.
//
// Luồng mỗi chu kỳ (REQ-A1):
//   IDLE --(đến hạn)--> ra lệnh đo DS18B20 + DHT20, mở cửa sổ lấy mẫu TDS --> WAIT (~800 ms, loop vẫn chạy)
//   WAIT --(xong cả ba)--> nhiệt độ nước -> TDS có bù nhiệt -> DHT20 -> gửi ESP-NOW
// Ngoài chu kỳ đo, mỗi vòng loop: xử lý lệnh từ Node B (REQ-A6), dò lại kênh nếu mất liên lạc (REQ-A5).
#include <Arduino.h>

#include "config.h"
#include "dht20_sensor.h"
#include "ds18b20_sensor.h"
#include "espnow_link.h"
#include "led.h"
#include "settings.h"
#include "tank_protocol.h"
#include "tds_sensor.h"

enum class Phase { IDLE, WAIT };

static Settings g_settings;
static Phase g_phase = Phase::IDLE;
static uint32_t g_cycle_start_ms = 0;
static uint16_t g_seq = 0;
static DataPacket g_pkt{};  // giữ giá trị cũ: trường bị lỗi không bị ghi 0 (REQ-A4)
static uint32_t g_last_scan_ms = 0;

// Lệnh trùng (Node B gửi lại vì mất ACK) chỉ thực thi một lần, nhưng vẫn trả lại ACK cũ (REQ-P4).
static bool g_has_last_cmd = false;
static uint16_t g_last_cmd_id = 0;
static AckPacket g_last_ack{};

static void fmtOrErr(char* buf, size_t n, bool ok, const char* fmt, float v) {
  if (ok) snprintf(buf, n, fmt, v);
  else snprintf(buf, n, "ERR");
}

// Giá trị mô phỏng khi DS18B20 hỏng (REQ-A8): hình sin chậm quanh 22 °C, cố ý đều đặn, không thêm nhiễu cho giống thật.
static float simWaterTemp() {
  constexpr uint32_t CYCLE_MS = 600000;
  return 22.0f + 0.5f * sinf(2.0f * PI * float(millis() % CYCLE_MS) / CYCLE_MS);
}

static void runMeasurement() {
  uint8_t status = 0;

  // --- Nhiệt độ nước ---
  float water_c = 25.0f;  // dùng để bù nhiệt TDS
  bool water_ok = ds18b20_read(&water_c);
  bool water_sim = !water_ok && SIM_WATER_TEMP_ON_FAIL;
  float water_shown = water_c;
  if (!water_ok) {
    // Không có nhiệt độ nước thật thì TDS tính ở 25 °C. Không bù bằng số mô phỏng vì sẽ làm sai số đo TDS thật.
    water_c = 25.0f;
    status |= ST_TDS_UNCOMPENSATED | (water_sim ? ST_WATER_SIM : ST_DS18B20_ERR);
    if (water_sim) water_shown = simWaterTemp();
  }
  if (water_ok || water_sim) g_pkt.water_temp_c100 = int16_t(lroundf(water_shown * 100));

  // --- TDS ---
  float ppm = 0;
  uint16_t mv = 0;
  bool tds_ok = tds_read(water_c, g_settings.tds_k, &ppm, &mv);
  if (tds_ok) g_pkt.tds_ppm_x10 = uint16_t(lroundf(ppm * 10));
  else status |= ST_TDS_ERR;
  g_pkt.tds_mv = mv;  // luôn gửi mV để debug, kể cả khi lỗi

  // --- Không khí: DHT20 (I2C) — REQ-A3. Lỗi thì giữ giá trị cũ kèm bit lỗi (REQ-A4) ---
  float air_t = 0, air_rh = 0;
  bool air_ok = dht20_read(&air_t, &air_rh);
  if (air_ok) {
    g_pkt.air_temp_c10 = int16_t(lroundf(air_t * 10));
    g_pkt.air_rh_x10 = uint16_t(lroundf(air_rh * 10));
  } else {
    status |= ST_DHT20_ERR;
  }

  // --- Đóng gói và gửi ---
  g_pkt.type = MSG_DATA;
  g_pkt.seq = g_seq++;
  g_pkt.uptime_ms = millis();
  g_pkt.status = status;
  g_pkt.led = led_get();
  g_pkt.period_ms = g_settings.period_ms;
  bool prev_ok = link_send_data(&g_pkt);  // MAC-ACK của gói trước (gói này chưa có kết quả)

  // --- Log một dòng mỗi chu kỳ (REQ-A7) ---
  char w[12], t[12], at[12], arh[12];
  fmtOrErr(w, sizeof(w), water_ok || water_sim, water_sim ? "SIM %.2f" : "%.2f", water_shown);
  fmtOrErr(t, sizeof(t), tds_ok, "%.1f", ppm);
  fmtOrErr(at, sizeof(at), air_ok, "%.1f", air_t);
  fmtOrErr(arh, sizeof(arh), air_ok, "%.1f", air_rh);
  Serial.printf("seq=%u water=%sC tds=%sppm mv=%u peak=%u | air %sC %s%% | status=0x%02X | ch=%u prev_tx=%s fail=%lu\n",
                g_pkt.seq, w, t, mv, tds_peak_mv(), at, arh, status, link_channel(), prev_ok ? "OK" : "FAIL",
                (unsigned long)link_fail_count());
}

// Áp dụng một lệnh, trả về ACK chứa giá trị THỰC TẾ sau khi áp dụng (REQ-P3).
static AckPacket executeCommand(const CmdPacket& c) {
  AckPacket a{};
  a.type = MSG_ACK;
  a.cmd_id = c.cmd_id;
  a.cmd = c.cmd;
  a.result = ACK_OK;
  switch (c.cmd) {
    case CMD_SET_PERIOD:
      if (c.arg >= int32_t(MIN_PERIOD_MS) && c.arg <= int32_t(MAX_PERIOD_MS)) {
        g_settings.period_ms = uint32_t(c.arg);
        settings_save(g_settings);
      } else {
        a.result = ACK_BAD_ARG;
      }
      a.value = int32_t(g_settings.period_ms);
      break;
    case CMD_GET_STATUS:
      a.value = int32_t(g_pkt.status) | (int32_t(led_get()) << 8);
      break;
    case CMD_SET_LED:
      if (c.arg == 0 || c.arg == 1) led_set(c.arg == 1);
      else a.result = ACK_BAD_ARG;
      a.value = led_get();
      break;
    case CMD_SET_TDS_K:  // arg = k x 1000
      if (c.arg >= 200 && c.arg <= 5000) {
        g_settings.tds_k = c.arg / 1000.0f;
        settings_save(g_settings);
      } else {
        a.result = ACK_BAD_ARG;
      }
      a.value = int32_t(lroundf(g_settings.tds_k * 1000));
      break;
    default:
      a.result = ACK_UNKNOWN_CMD;
      break;
  }
  return a;
}

static void handleCommands() {
  CmdPacket c;
  while (link_poll_command(&c)) {
    if (c.cmd == CMD_SYNC_CHANNEL) {
      // Node B báo kênh thật của nó. Lệch kênh (do dò ra kênh kề) thì chuyển hẳn sang và lưu NVS. Không ACK.
      uint8_t ch = uint8_t(c.arg);
      if (ch >= 1 && ch <= 13 && ch != link_channel()) {
        Serial.printf("SYNC: Node B on ch %u, moving from ch %u\n", ch, link_channel());
        link_set_channel(ch);
        g_settings.espnow_channel = ch;
        settings_save(g_settings);
      }
      continue;
    }
    bool duplicate = g_has_last_cmd && c.cmd_id == g_last_cmd_id;
    if (!duplicate) {
      g_last_ack = executeCommand(c);
      g_last_cmd_id = c.cmd_id;
      g_has_last_cmd = true;
    }
    AckPacket a = g_last_ack;
    link_send_ack(&a);
    Serial.printf("CMD id=%u cmd=%u arg=%ld -> result=%u value=%ld%s\n", c.cmd_id, c.cmd, (long)c.arg, a.result,
                  (long)a.value, duplicate ? " (duplicate, not re-executed)" : "");
  }
}

static void maybeRescanChannel() {
  if (link_fail_count() < LINK_FAIL_BEFORE_SCAN) return;
  if (g_last_scan_ms != 0 && millis() - g_last_scan_ms < SCAN_RETRY_MS) return;
  g_last_scan_ms = millis();
  Serial.printf("Link lost on ch %u, scanning...\n", link_channel());
  uint8_t ch = link_scan_channel();
  if (ch) {
    Serial.printf("Node B found on ch %u\n", ch);
    if (ch != g_settings.espnow_channel) {
      g_settings.espnow_channel = ch;
      settings_save(g_settings);
    }
  } else {
    Serial.println("Node B not found, retry in 30 s");
  }
}

void setup() {
  Serial.begin(115200);
  delay(1500);  // chờ USB-CDC kết nối để không mất log khởi động
  Serial.println("\n=== Node A (YoloUNO) ===");

  settings_load(&g_settings);
  led_begin();
  bool ds_found = ds18b20_begin(PIN_DS18B20);
  tds_begin(PIN_TDS);
  bool dht_found = dht20_begin(PIN_I2C_SDA, PIN_I2C_SCL);
  bool link_ok = link_begin(NODE_B_MAC, g_settings.espnow_channel);

  Serial.printf("period=%lu ms, tds_k=%.3f, DS18B20 %s, DHT20 %s, ESP-NOW %s on ch %u\n",
                (unsigned long)g_settings.period_ms, g_settings.tds_k, ds_found ? "found" : "NOT found",
                dht_found ? "found" : "NOT found", link_ok ? "ready" : "INIT FAILED", link_channel());
  g_cycle_start_ms = millis() - g_settings.period_ms;  // đo ngay chu kỳ đầu
}

void loop() {
  uint32_t now = millis();
  switch (g_phase) {
    case Phase::IDLE:
      if (now - g_cycle_start_ms >= g_settings.period_ms) {
        g_cycle_start_ms = now;  // mốc chu kỳ cố định, không trôi theo thời gian đo
        ds18b20_start_conversion();
        dht20_start_measurement();  // DHT20 cần ~80 ms, nằm gọn trong 750 ms chờ DS18B20
        tds_start_sampling();
        g_phase = Phase::WAIT;
      }
      break;
    case Phase::WAIT:
      tds_poll();
      if (ds18b20_conversion_done() && tds_sampling_done()) {
        runMeasurement();
        g_phase = Phase::IDLE;
      }
      break;
  }
  handleCommands();
  if (g_phase == Phase::IDLE) maybeRescanChannel();  // không dò kênh giữa lúc đang chờ cảm biến
}
