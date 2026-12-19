#include "ota_client.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <PubSubClient.h>
#include <Update.h>
#include <WiFi.h>
#include <esp_ota_ops.h>
#include <mbedtls/md.h>

#include "config.h"
#include "serial_link.h"  // LOG
#include "wifi_manager.h"

// Vì sao dùng task riêng: nối MQTT, hỏi DNS và chờ khối firmware đều có thể chặn vài giây.
// Nếu đặt trong loop() thì đường ESP-NOW -> Serial bị dừng theo (REQ-B4).
// Chỉ task này dùng s_mqtt; loop() chỉ đọc các biến trạng thái.

constexpr uint32_t CHUNK = 4096;  // bằng một sector flash
// Rộng tay vì Wi-Fi 2,4 GHz có lúc nghẽn vài giây (ping đo được tới 2 s, mất 50%); task riêng nên chờ lâu không hại gì.
constexpr uint8_t CHUNK_TRIES = 8;
constexpr uint32_t CHUNK_TIMEOUT_MS = 10000;
constexpr uint32_t RECONNECT_MS = 10000;
constexpr uint32_t CONFIRM_MS = 180000;  // bản mới phải nối được MQTT trong thời gian này

static const char T_TELEMETRY[] = "v1/devices/me/telemetry";
static const char T_ATTR[] = "v1/devices/me/attributes";
static const char T_ATTR_RESP[] = "v1/devices/me/attributes/response/";
static const char FW_KEYS[] = "fw_title,fw_version,fw_size,fw_checksum,fw_checksum_algorithm";

static WiFiClient s_net;
static PubSubClient s_mqtt(s_net);
static Preferences s_nvs;
static const char* s_token = "";
static char s_client_id[32];

static volatile bool s_connected = false;
static const char* volatile s_state = "IDLE";
static volatile uint8_t s_progress = 0;
static volatile bool s_restart = false;

struct FwInfo {
  char title[32], version[24], checksum[130], algo[12];
  uint32_t size;
};
static FwInfo s_fw;
static bool s_fw_ready = false;  // đã có cấu hình fw_* mới, chờ task xử lý
static bool s_ask_fw = false;    // cần hỏi lại CoreIOT
static char s_skip[24] = "";     // phiên bản đã hỏng: không tự tải lại cho đến khi CoreIOT gán lại
static bool s_unconfirmed = false;       // đang chạy bản mới, chưa xác nhận
static bool s_report_rollback = false;   // vừa bị quay về bản cũ

// Khối đang chờ: callback MQTT ghi thẳng vào flash rồi bật s_chunk_done.
static bool s_updating = false;
static uint32_t s_req_id = 0, s_want = 0, s_want_len = 0;
static bool s_chunk_done = false, s_write_err = false;
static mbedtls_md_context_t s_hash;

// ---- log ----
// Chỉ loop() được ghi Serial: nếu task in chen vào giữa một dòng JSON thì Gateway không đọc được dòng đó.
struct LogLine { char text[120]; };
static QueueHandle_t s_log = nullptr;

static void tlog(const char* fmt, ...) {
  LogLine l;
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(l.text, sizeof(l.text), fmt, ap);
  va_end(ap);
  xQueueSend(s_log, &l, 0);  // đầy thì bỏ, không chờ
}

// ---- báo cáo lên CoreIOT ----
static void publishJson(const char* topic, const JsonDocument& d) {
  char buf[256];
  serializeJson(d, buf, sizeof(buf));
  s_mqtt.publish(topic, buf);
}

static void sendState(const char* state, const char* err = nullptr) {
  s_state = state;
  JsonDocument d;
  d["fw_state"] = state;
  d["current_fw_title"] = FW_TITLE;
  d["current_fw_version"] = FW_VERSION;
  d["fw_error"] = err ? err : "";  // luôn gửi để xóa lỗi cũ trên dashboard
  publishJson(T_TELEMETRY, d);
  tlog("OTA fw_state=%s%s%s", state, err ? " error=" : "", err ? err : "");
}

static void askFirmware() {
  char topic[64];
  snprintf(topic, sizeof(topic), "v1/devices/me/attributes/request/%u", unsigned(++s_req_id));
  JsonDocument d;
  d["sharedKeys"] = FW_KEYS;
  publishJson(topic, d);
}

// ---- nhận MQTT ----
static void onChunk(uint32_t req, uint32_t idx, const uint8_t* data, unsigned len) {
  // Khối đến muộn của lần xin trước có thể về sau khi đã xin lại: chỉ nhận đúng khối đang chờ.
  if (!s_updating || s_chunk_done || req != s_req_id || idx != s_want || len != s_want_len) return;
  if (Update.write(const_cast<uint8_t*>(data), len) != len) s_write_err = true;
  else mbedtls_md_update(&s_hash, data, len);
  s_chunk_done = true;
}

static void onMessage(char* topic, uint8_t* payload, unsigned len) {
  unsigned req, idx;
  if (sscanf(topic, "v2/fw/response/%u/chunk/%u", &req, &idx) == 2) {
    onChunk(req, idx, payload, len);
    return;
  }
  JsonDocument d;
  if (deserializeJson(d, payload, len)) return;
  if (strncmp(topic, T_ATTR_RESP, strlen(T_ATTR_RESP)) == 0) {
    JsonObjectConst a = d["shared"];
    if (a["fw_version"].isNull()) return;  // chưa gán firmware nào
    strlcpy(s_fw.title, a["fw_title"] | "", sizeof(s_fw.title));
    strlcpy(s_fw.version, a["fw_version"] | "", sizeof(s_fw.version));
    strlcpy(s_fw.checksum, a["fw_checksum"] | "", sizeof(s_fw.checksum));
    strlcpy(s_fw.algo, a["fw_checksum_algorithm"] | "", sizeof(s_fw.algo));
    s_fw.size = a["fw_size"] | 0u;
    s_fw_ready = true;
  } else if (strcmp(topic, T_ATTR) == 0 && !d["fw_version"].isNull()) {
    // CoreIOT vừa gán firmware: cho phép thử lại cả bản từng hỏng, rồi hỏi đủ bộ thuộc tính.
    s_skip[0] = 0;
    s_nvs.remove("skip");
    s_ask_fw = true;
  }
}

// ---- kết nối ----
static bool connectMqtt() {
  if (!s_mqtt.connect(s_client_id, s_token, nullptr)) {
    tlog("MQTT connect failed, rc=%d", s_mqtt.state());
    return false;
  }
  s_mqtt.subscribe(T_ATTR);
  s_mqtt.subscribe("v1/devices/me/attributes/response/+");
  s_mqtt.subscribe("v2/fw/response/+/chunk/+");
  JsonDocument d;
  d["current_fw_title"] = FW_TITLE;
  d["current_fw_version"] = FW_VERSION;
  publishJson(T_TELEMETRY, d);
  s_connected = true;
  tlog("MQTT connected as tank-bridge, fw %s", FW_VERSION);
  return true;
}

// Chạy s_mqtt.loop() đến khi done bật hoặc hết giờ.
static bool pump(const bool& done, uint32_t timeout_ms) {
  uint32_t t0 = millis();
  while (!done && millis() - t0 < timeout_ms) {
    if (!s_mqtt.loop()) return false;  // mất kết nối
    vTaskDelay(pdMS_TO_TICKS(2));
  }
  return done;
}

static void markBad(const char* version) {
  strlcpy(s_skip, version, sizeof(s_skip));
  s_nvs.putString("skip", s_skip);
}

static void fail(const char* err) {
  if (Update.isRunning()) Update.abort();  // phân vùng khởi động chưa đổi nên bản đang chạy vẫn nguyên
  markBad(s_fw.version);
  sendState("FAILED", err);
}

// ---- tải và ghi ----
static bool downloadChunk(uint32_t idx, uint32_t chunks) {
  s_want = idx;
  s_want_len = (idx + 1 < chunks) ? CHUNK : s_fw.size - idx * CHUNK;
  for (uint8_t t = 0; t < CHUNK_TRIES; ++t) {
    if (!s_mqtt.connected()) {
      s_connected = false;
      tlog("OTA chunk %u: reconnecting", unsigned(idx));
      vTaskDelay(pdMS_TO_TICKS(2000));
      if (!wifi_connected() || !connectMqtt()) continue;
    }
    char topic[64], body[12];
    snprintf(topic, sizeof(topic), "v2/fw/request/%u/chunk/%u", unsigned(s_req_id), unsigned(idx));
    snprintf(body, sizeof(body), "%u", unsigned(CHUNK));
    s_chunk_done = false;
    s_mqtt.publish(topic, body);
    if (pump(s_chunk_done, CHUNK_TIMEOUT_MS)) return !s_write_err;
    tlog("OTA chunk %u: no answer (try %u)", unsigned(idx), t + 1);
  }
  return false;
}

static bool checksumOk(const uint8_t* digest, uint8_t n) {
  char hex[2 * MBEDTLS_MD_MAX_SIZE + 1];
  for (uint8_t i = 0; i < n; ++i) snprintf(hex + 2 * i, 3, "%02x", digest[i]);
  return strcasecmp(hex, s_fw.checksum) == 0;
}

static void runUpdate() {
  if (strcmp(s_fw.title, FW_TITLE) != 0) return sendState("FAILED", "fw_title is not for this device");
  if (strcmp(s_fw.version, FW_VERSION) == 0) {
    tlog("OTA: fw %s is up to date", FW_VERSION);
    return sendState("UPDATED");  // gán lại bản đang chạy: xóa FAILED cũ trên CoreIOT
  }
  if (strcmp(s_fw.version, s_skip) == 0) return tlog("OTA: skip %s, it failed before. Assign it again to retry", s_skip);
  const mbedtls_md_info_t* md = mbedtls_md_info_from_string(s_fw.algo);  // "SHA256", "SHA384", "SHA512", "MD5"
  if (!md) return fail("unsupported checksum algorithm");
  if (s_fw.size == 0 || !Update.begin(s_fw.size)) return fail("image does not fit the OTA partition");

  const uint32_t chunks = (s_fw.size + CHUNK - 1) / CHUNK, t0 = millis();
  tlog("OTA %s -> %s, %u bytes, %u chunks", FW_VERSION, s_fw.version, unsigned(s_fw.size), unsigned(chunks));
  mbedtls_md_init(&s_hash);
  mbedtls_md_setup(&s_hash, md, 0);
  mbedtls_md_starts(&s_hash);
  s_progress = 0;
  s_write_err = false;
  sendState("DOWNLOADING");
  ++s_req_id;
  s_updating = true;
  bool ok = true;
  for (uint32_t i = 0; ok && i < chunks; ++i) {
    ok = downloadChunk(i, chunks);
    if (!ok) break;
    uint8_t pct = (i + 1) * 100 / chunks;
    if (pct / 10 != s_progress / 10) tlog("OTA download %u%% (%u ms)", pct, unsigned(millis() - t0));
    s_progress = pct;
  }
  s_updating = false;
  uint8_t digest[MBEDTLS_MD_MAX_SIZE];
  mbedtls_md_finish(&s_hash, digest);
  mbedtls_md_free(&s_hash);
  if (!ok) return fail(s_write_err ? "flash write error" : "download timeout");
  sendState("DOWNLOADED");

  if (!checksumOk(digest, mbedtls_md_get_size(md))) return fail("checksum mismatch");
  sendState("VERIFIED");
  sendState("UPDATING");
  s_nvs.putString("pend", s_fw.version);  // để lần khởi động sau biết là vừa cập nhật hay vừa bị quay lại
  if (!Update.end()) {                    // tới đây mới đổi phân vùng khởi động
    s_nvs.remove("pend");
    return fail(Update.errorString());
  }
  tlog("OTA done in %u ms, restarting", unsigned(millis() - t0));
  bool never = false;
  pump(never, 500);  // cho gói cuối đi hết
  s_mqtt.disconnect();
  s_connected = false;
  s_restart = true;
  vTaskDelay(portMAX_DELAY);
}

// Core Arduino mặc định đánh dấu bản mới là tốt ngay khi vừa khởi động. Trả về true để tự quyết định:
// chỉ xác nhận sau khi nối lại được CoreIOT, còn không thì bootloader quay về bản cũ.
extern "C" bool verifyRollbackLater() { return true; }

static void otaTask(void*) {
  uint32_t last_try = 0;
  bool tried = false;
  for (;;) {
    vTaskDelay(pdMS_TO_TICKS(20));
    if (s_unconfirmed && !s_connected && millis() > CONFIRM_MS) {
      tlog("OTA: new fw cannot reach CoreIOT, rolling back");
      vTaskDelay(pdMS_TO_TICKS(300));
      esp_ota_mark_app_invalid_rollback_and_reboot();
    }
    if (!s_mqtt.loop()) {
      if (s_connected) tlog("MQTT lost");
      s_connected = false;
      if (!wifi_connected() || (tried && millis() - last_try < RECONNECT_MS)) continue;
      tried = true;
      last_try = millis();
      if (!connectMqtt()) continue;
      if (s_unconfirmed) {
        esp_ota_mark_app_valid_cancel_rollback();
        s_nvs.remove("pend");
        s_unconfirmed = false;
        sendState("UPDATED");
      } else if (s_report_rollback) {
        s_report_rollback = false;
        sendState("FAILED", "new firmware did not work, rolled back");
      }
      s_ask_fw = true;
    }
    if (s_ask_fw) {
      s_ask_fw = false;
      askFirmware();
    }
    if (s_fw_ready) {
      s_fw_ready = false;
      runUpdate();
    }
  }
}

bool ota_begin(const char* token) {
  s_log = xQueueCreate(24, sizeof(LogLine));
  s_nvs.begin("ota", false);
  // isKey trước: getString với khóa chưa có in một dòng lỗi ra Serial
  if (s_nvs.isKey("skip")) strlcpy(s_skip, s_nvs.getString("skip").c_str(), sizeof(s_skip));
  String pend = s_nvs.isKey("pend") ? s_nvs.getString("pend") : String();
  if (pend == FW_VERSION) {
    s_unconfirmed = true;
  } else {
    if (pend.length()) {  // đã ghi bản khác nhưng giờ vẫn chạy bản này: bootloader vừa quay lại
      s_report_rollback = true;
      markBad(pend.c_str());
      s_nvs.remove("pend");
    }
    esp_ota_mark_app_valid_cancel_rollback();  // bản nạp qua USB: không cần xác nhận
  }
  if (!token[0]) {
    LOG("OTA off: no token");
    return false;
  }
  s_token = token;
  snprintf(s_client_id, sizeof(s_client_id), "tank-bridge-%06x", unsigned(ESP.getEfuseMac() >> 24));
  s_net.setTimeout(10);  // giây
  s_mqtt.setServer(COREIOT_HOST, COREIOT_PORT);
  s_mqtt.setBufferSize(CHUNK + 128);  // một khối + topic
  s_mqtt.setSocketTimeout(15);
  s_mqtt.setKeepAlive(60);
  s_mqtt.setCallback(onMessage);
  return xTaskCreate(otaTask, "ota", 8192, nullptr, 1, nullptr) == pdPASS;
}

void ota_loop() {
  LogLine l;
  while (s_log && xQueueReceive(s_log, &l, 0) == pdTRUE) LOG("%s", l.text);
  if (s_restart) {
    Serial.flush();
    ESP.restart();
  }
}

OtaStatus ota_status() { return {s_connected, s_state, s_progress}; }
