# Spec — module, giao diện hàm, giao thức

Mỗi yêu cầu có mã `REQ-xx`. `plan.md` và `checklist.md` tham chiếu các mã này. Chữ ký hàm ở đây là **hợp đồng**: muốn đổi thì sửa spec trước, rồi mới sửa code.

Giá trị mặc định tạm (đổi được qua lệnh/cấu hình, chốt lại sau khi đo): chu kỳ đo **5000 ms** (cho phép 2000–60000), Node A bị coi là offline nếu **3 chu kỳ** liên tiếp không có dữ liệu, gateway chờ ACK tối đa **3000 ms**.

## 0. Cấu trúc repo

```
AI.md
docs/                      context.md, spec.md, plan.md, checklist.md, evidence/ (log, ảnh)
shared/tank_protocol/      tank_protocol.h, tank_protocol.cpp, library.json
firmware/node_a/           platformio.ini, src/{main.cpp, config.h, settings.*, ds18b20_sensor.*, tds_sensor.*, modbus_rtu.*, sht40_rs485.*, espnow_link.*, led.*}
firmware/node_b/           platformio.ini, src/{main.cpp, config.h, secrets.example.h, wifi_manager.*, espnow_bridge.*, serial_link.*, web_ui.*, ota_client.*}
gateway/                   requirements.txt, config.example.yaml, main.py, gw/{config.py, serial_link.py, coreiot_client.py, storage.py, command_router.py, web.py}, gw/static/index.html
coreiot/                   dashboard.json, rulechain.json (export từ CoreIOT)
tools/                     script đo đạc (độ trễ, mất gói)
README.md
```

PlatformIO:
- `platform = espressif32@6.9.0` (Arduino-ESP32 2.0.x), `framework = arduino`, `lib_extra_dirs = ../../shared`, `monitor_speed = 115200`.
- Node A: `board = esp32-s3-devkitc-1`; flash/USB-CDC xác nhận ở P0.
- Node B: `board = esp32doit-devkit-v1`, `board_build.partitions = min_spiffs.csv` (có 2 phân vùng OTA).
- Thư viện: `paulstoffregen/OneWire`, `milesburton/DallasTemperature`, `bblanchon/ArduinoJson@^7`, `thingsboard/ThingsBoard` (ghim phiên bản lúc tạo project và đọc API OTA của đúng bản đó). Modbus **tự viết** (phục vụ giải thích T02).

## 1. Thư viện chung `shared/tank_protocol` (REQ-P)

```cpp
#define TANK_PROTO_VERSION 1
enum MsgType : uint8_t { MSG_DATA = 1, MSG_CMD = 2, MSG_ACK = 3 };
enum CmdCode : uint8_t { CMD_SET_PERIOD = 1, CMD_GET_STATUS = 2, CMD_SET_LED = 3, CMD_SET_TDS_K = 4 };
enum AckResult : uint8_t { ACK_OK = 0, ACK_BAD_ARG = 1, ACK_UNKNOWN_CMD = 2, ACK_BUSY = 3 };
enum StatusBit : uint8_t { ST_DS18B20_ERR = 1<<0, ST_TDS_ERR = 1<<1, ST_SHT40_ERR = 1<<2, ST_TDS_UNCOMPENSATED = 1<<3 };

struct __attribute__((packed)) DataPacket {   // A → B
  uint8_t  ver, type;          // TANK_PROTO_VERSION, MSG_DATA
  uint16_t seq;                // tăng 1 mỗi mẫu, quay vòng
  uint32_t uptime_ms;          // millis() của Node A
  int16_t  water_temp_c100;    // °C × 100
  uint16_t tds_ppm_x10;        // ppm × 10
  uint16_t tds_mv;             // điện áp ADC đã lọc (debug)
  int16_t  air_temp_c10;       // °C × 10 (giữ nguyên độ phân giải SHT40)
  uint16_t air_rh_x10;         // %RH × 10
  uint8_t  status;             // StatusBit; bit lỗi = 1 thì trường tương ứng KHÔNG hợp lệ
  uint8_t  led;                // 0/1 trạng thái LED thực tế
  uint32_t period_ms;          // chu kỳ đo hiện hành
  uint16_t crc;                // CRC16-Modbus của mọi byte trước nó
};
struct __attribute__((packed)) CmdPacket { uint8_t ver, type; uint16_t cmd_id; uint8_t cmd, reserved; int32_t arg; uint16_t crc; };   // B → A
struct __attribute__((packed)) AckPacket { uint8_t ver, type; uint16_t cmd_id; uint8_t cmd, result; int32_t value; uint16_t crc; };  // A → B
static_assert(sizeof(DataPacket) == 26 && sizeof(CmdPacket) == 12 && sizeof(AckPacket) == 12, "packet size");

uint16_t crc16_modbus(const uint8_t* data, size_t len);              // dùng chung cho Modbus và gói ESP-NOW
void     proto_seal(void* pkt, size_t len);                          // ghi ver (nếu cần) + tính crc vào 2 byte cuối
bool     proto_check(const void* pkt, size_t len, MsgType expected); // đúng độ dài, ver, type, crc
```

- **REQ-P1** Cả hai node dùng chung đúng một header. Kiểu dữ liệu cố định độ rộng, `packed`, có `static_assert` kích thước.
- **REQ-P2** Gói sai độ dài/ver/CRC bị loại và tăng bộ đếm lỗi. Không crash.
- **REQ-P3** Ý nghĩa `arg` / `value` theo lệnh: `SET_PERIOD` arg = ms; `SET_LED` arg = 0/1; `SET_TDS_K` arg = k×1000; `GET_STATUS` value = status|led<<8. ACK `value` trả về giá trị **thực tế sau khi áp dụng**.
- **REQ-P4** Lệnh trùng `cmd_id` (do gửi lại) chỉ thực thi một lần nhưng vẫn trả ACK.

## 2. Node A — YoloUNO (REQ-A)

`config.h`: `PIN_TDS=1, PIN_DS18B20=5, PIN_RS485_TX=17, PIN_RS485_RX=18, PIN_RGB_LED=45, SHT40_ADDR=1, SHT40_BAUD=4800, NODE_B_MAC[6]`, các ngưỡng hợp lệ.

```cpp
// settings.h — lưu NVS (Preferences)
struct Settings { uint32_t period_ms; float tds_k; uint8_t espnow_channel; };
void settings_load(Settings* s);            // giá trị mặc định nếu NVS trống/hỏng
bool settings_save(const Settings& s);

// ds18b20_sensor.h — không chặn
bool ds18b20_begin(uint8_t pin);            // false nếu không tìm thấy thiết bị
void ds18b20_start_conversion();            // setWaitForConversion(false)
bool ds18b20_conversion_done();             // đã đủ 750 ms (12-bit)
bool ds18b20_read(float* temp_c);           // false nếu -127/85 lúc khởi động/ngoài [-10, 85]

// tds_sensor.h
void     tds_begin(uint8_t adc_pin);                         // analogSetPinAttenuation 11dB
uint16_t tds_read_mv(uint8_t samples = 15);                 // median của N lần analogReadMilliVolts
float    tds_compute_ppm(uint16_t mv, float water_temp_c, float k);  // hàm thuần, test được
bool     tds_read(float water_temp_c, float k, float* ppm, uint16_t* mv_out);

// modbus_rtu.h
enum ModbusResult { MB_OK, MB_TIMEOUT, MB_CRC_ERR, MB_EXCEPTION, MB_BAD_FRAME };
void         modbus_begin(HardwareSerial& port, uint32_t baud, int8_t rx_pin, int8_t tx_pin);
ModbusResult modbus_read_holding(uint8_t addr, uint16_t start_reg, uint16_t count, uint16_t* out, uint32_t timeout_ms = 200);
const char*  modbus_result_str(ModbusResult r);

// sht40_rs485.h
bool         sht40_begin();                                   // gọi modbus_begin với config
ModbusResult sht40_read(float* air_temp_c, float* air_rh);    // đọc 0x0000..0x0001 trong 1 lệnh

// espnow_link.h
bool    link_begin(const uint8_t peer_mac[6], uint8_t channel_hint);
bool    link_send_data(DataPacket* pkt);        // seal + gửi; trả kết quả lần gửi trước (send_cb)
bool    link_poll_command(CmdPacket* out);      // lấy từ hàng đợi do recv callback nạp
bool    link_send_ack(AckPacket* ack);
uint8_t link_scan_channel();                    // thử kênh 1..13, giữ kênh có MAC-ACK thành công; 0 nếu thất bại
uint8_t link_channel();
uint32_t link_fail_count();

// led.h
void led_begin();  void led_set(bool on);  bool led_get();   // neopixelWrite trên GPIO45
```

Hành vi (`main.cpp` dùng `millis()`, **không `delay()` dài**):
- **REQ-A1** Mỗi chu kỳ: bắt đầu chuyển đổi DS18B20 → khi xong đọc nhiệt độ nước → đọc TDS (bù nhiệt) → đọc SHT40 → đóng gói → gửi. Một vòng loop không chặn quá 250 ms.
- **REQ-A2** TDS: `V_comp = V / (1 + 0.02·(T−25))`; `ppm = k·0.5·(133.42·V³ − 255.86·V² + 857.39·V)`, với V tính bằng volt. Nếu DS18B20 lỗi: dùng 25 °C và bật `ST_TDS_UNCOMPENSATED`. mV < 5 → ppm = 0 hợp lệ (nước cất/khô); mV > 2400 → `ST_TDS_ERR`.
- **REQ-A3** SHT40: một lệnh FC03 đọc 2 thanh ghi. Nhiệt độ ép kiểu `int16_t` (giá trị âm). Kiểm tra địa chỉ, FC, byte count, CRC. Lỗi → bật `ST_SHT40_ERR` và log `modbus_result_str`.
- **REQ-A4** Lỗi cảm biến **không** ghi thành giá trị 0: trường đó giữ giá trị cũ kèm bit lỗi; phía nhận phải bỏ qua.
- **REQ-A5** ESP-NOW: lúc khởi động dùng kênh lưu NVS. Sau 5 lần gửi thất bại liên tiếp → `link_scan_channel()`, lưu kênh mới.
- **REQ-A6** Lệnh nhận được thì xử lý trong `loop()` (không xử lý trong callback), kiểm tra tham số, áp dụng, lưu NVS nếu là cấu hình, rồi gửi ACK. `SET_PERIOD` ngoài [2000, 60000] → `ACK_BAD_ARG`.
- **REQ-A7** Log Serial mỗi chu kỳ: seq, giá trị, mV, status, kết quả Modbus, kênh, kết quả gửi. Dùng làm minh chứng T02/T06.

## 3. Node B — ESP32 DevKit V1 (REQ-B)

`config.h`: `NODE_A_MAC[6]`, `FALLBACK_CHANNEL=1`, `FW_TITLE="tank-bridge"`, `FW_VERSION="1.0.0"`, `COREIOT_HOST="app.coreiot.io"`, `COREIOT_PORT=1883`. `secrets.h` (không commit): `WIFI_SSID`, `WIFI_PASS`, `BRIDGE_TOKEN`.

```cpp
// wifi_manager.h
bool    wifi_begin(const char* ssid, const char* pass, uint32_t timeout_ms);  // WIFI_STA; false → chạy không Wi-Fi ở FALLBACK_CHANNEL
bool    wifi_connected();
uint8_t wifi_channel();
void    wifi_loop();                       // tự kết nối lại; log khi kênh đổi

// espnow_bridge.h
bool     bridge_begin();                                   // peer = NODE_A_MAC, kênh hiện tại
bool     bridge_get_latest(DataPacket* out, uint32_t* age_ms);
bool     bridge_node_a_online();                           // age < 3 × period_ms
bool     bridge_send_cmd(uint16_t cmd_id, CmdCode cmd, int32_t arg);  // gửi lại tối đa 3 lần nếu MAC-ACK thất bại
bool     bridge_poll_ack(AckPacket* out);
struct BridgeStats { uint32_t rx_ok, rx_bad, seq_gaps, tx_fail; };
BridgeStats bridge_stats();

// serial_link.h — UART0 115200, giao thức ở mục 4
void serial_begin();
void serial_poll();                                        // đọc dòng, parse lệnh → bridge_send_cmd
void serial_send_data(const DataPacket& p, uint32_t age_ms);
void serial_send_ack(const AckPacket& a);
void serial_send_status();                                 // mỗi 10 s
#define LOG(fmt, ...)  Serial.printf("# " fmt "\n", ##__VA_ARGS__)   // log phải bắt đầu bằng '#'

// web_ui.h — WebServer đồng bộ cổng 80, mDNS "tank-bridge.local"
void web_begin();
void web_loop();

// ota_client.h — ThingsBoard SDK, device "tank-bridge"
bool ota_begin();      // MQTT kết nối, gửi current_fw_title/current_fw_version, subscribe OTA
void ota_loop();       // giữ kết nối; khi có fw mới: tải chunk, kiểm checksum, ghi phân vùng, báo fw_state, restart
```

- **REQ-B1** Cầu nối không mất gói vì định dạng: mỗi DataPacket hợp lệ đều xuất ra đúng một dòng JSON `data`. Dò `seq` để đếm gói mất.
- **REQ-B2** `cmd_id` do nơi phát lệnh cấp: Gateway dùng 1–32767, web dùng 32768–65535. ACK chuyển về đúng nơi phát (Serial hoặc web).
- **REQ-B3** Web (T07): trang `/` tự cập nhật mỗi 2 s bằng `fetch`; hiển thị 4 số đo, status, tuổi dữ liệu, trạng thái Node A/Wi-Fi/MQTT. Có nút LED và ô đổi chu kỳ; kết quả lấy **theo ACK**, không tự đổi giao diện trước.
  - `GET /api/data` → JSON như dòng `data` + `node_a_online`.
  - `POST /api/cmd` body `{"cmd":"set_led"|"set_period"|"get_status"|"set_tds_k","value":n}` → `{"cmd_id":n}`.
  - `GET /api/ack?id=n` → `{"done":bool,"result":"ok"|...,"value":n}`.
- **REQ-B4** Mất Wi-Fi hoặc MQTT không được dừng đường ESP-NOW → Serial. OTA và web là phần phụ.
- **REQ-B5** OTA (T14): bản 1.0.0 → 1.0.1 (khác biệt nhìn thấy được, ví dụ chuỗi version trên web và trong `status`). Báo `fw_state` theo chuẩn ThingsBoard (DOWNLOADING → DOWNLOADED → VERIFIED → UPDATING → UPDATED / FAILED). Checksum sai thì không ghi đè firmware đang chạy.

## 4. Giao thức Serial Node B ↔ Gateway (REQ-S)

Mỗi dòng là một JSON object kết thúc `\n`. Dòng bắt đầu bằng `#` là log, gateway chỉ ghi lại, không parse.

```json
B→GW {"t":"data","seq":12,"up":123456,"age":40,"water_temperature_c":26.31,"tds_ppm":182.4,"tds_mv":512,
      "air_temperature_c":29.1,"air_humidity_pct":71.3,"status":0,"led":1,"period_ms":5000}
B→GW {"t":"ack","id":7,"cmd":"set_led","result":"ok","value":1}
B→GW {"t":"status","fw":"1.0.0","node_a_online":true,"wifi":true,"mqtt":true,"ch":6,"rx_ok":100,"rx_bad":0,"seq_gaps":1,"tx_fail":0}
GW→B {"t":"cmd","id":7,"cmd":"set_led","value":1}
```

- **REQ-S1** Trường cảm biến bị lỗi (theo `status`) phải là `null` trong JSON, không phải 0.
- **REQ-S2** Tên lệnh: `set_period`, `get_status`, `set_led`, `set_tds_k`. Lệnh không hợp lệ → `ack` với `result:"bad_request"`.

## 5. Gateway laptop — Python (REQ-G)

`config.yaml`: `serial.port`, `serial.baud`, `coreiot.host`, `coreiot.port`, `coreiot.token` (device `tank-monitor`), `web.port=8080`, `db_path`, `ack_timeout_s=3`, `stale_after_s`.

```python
# gw/config.py
@dataclass class Config: ...
def load_config(path: str) -> Config

# gw/serial_link.py
class SerialLink:
    def __init__(self, port: str, baud: int): ...
    def open(self) -> bool                      # tự thử lại mỗi 2 s nếu rút cáp
    def read_message(self, timeout: float) -> dict | None   # bỏ dòng '#', JSON lỗi → log, trả None
    def send_command(self, cmd_id: int, cmd: str, value) -> None
    @property
    def connected(self) -> bool

# gw/coreiot_client.py  (paho-mqtt 2.x, CallbackAPIVersion.VERSION2, username = token)
class CoreIotClient:
    def __init__(self, host: str, port: int, token: str): ...
    def start(self) -> None                                         # loop_start, tự kết nối lại
    def publish_telemetry(self, values: dict, ts_ms: int | None = None) -> bool   # v1/devices/me/telemetry
    def publish_attributes(self, attrs: dict) -> bool                              # v1/devices/me/attributes
    def set_rpc_handler(self, fn: Callable[[str, str, Any], None]) -> None        # (request_id, method, params)
    def send_rpc_response(self, request_id: str, result: Any) -> None             # v1/devices/me/rpc/response/{id}
    @property
    def connected(self) -> bool

# gw/storage.py  (SQLite)
class Storage:
    def __init__(self, db_path: str): ...
    def insert_sample(self, sample: dict, received_ms: int) -> None
    def latest(self) -> dict | None
    def history(self, key: str, since_ms: int, limit: int = 2000) -> list[tuple[int, float]]
    def log_event(self, kind: str, detail: str) -> None   # mất/kết nối lại, lệnh, lỗi cảm biến
    def events(self, limit: int = 100) -> list[dict]

# gw/command_router.py
class CommandRouter:
    def __init__(self, link: SerialLink, timeout_s: float): ...
    def submit(self, cmd: str, value, on_done: Callable[[dict], None]) -> int   # cấp cmd_id 1..32767
    def handle_ack(self, ack: dict) -> None
    def sweep_timeouts(self, now: float) -> None          # quá hạn → on_done({"result":"timeout"})

# gw/web.py  (Flask)
def create_app(storage: Storage, router: CommandRouter, state: "GatewayState") -> Flask
#  GET /            giao diện (static/index.html, Chart.js từ CDN)
#  GET /api/latest  số đo mới nhất + stale + trạng thái link/CoreIOT/Node A
#  GET /api/history?key=tds_ppm&minutes=60
#  GET /api/events
#  POST /api/command {"cmd":..., "value":...} → chờ ACK (≤ timeout) rồi trả kết quả

# main.py: thread đọc serial, thread MQTT (paho), thread Flask, vòng sweep timeouts; Ctrl+C dừng gọn.
```

- **REQ-G1** Mỗi dòng `data` → lưu SQLite → publish telemetry (key ở mục 6, thêm `sample_seq`, `sensor_status`). Bỏ qua các trường `null`.
- **REQ-G2** Ánh xạ RPC CoreIOT → lệnh:

  | RPC method | params | lệnh xuống | phản hồi RPC |
  |---|---|---|---|
  | `setStateLED` | bool | `set_led` | trạng thái LED thực tế từ ACK |
  | `getStateLED` | — | (cache từ `data`) | bool |
  | `setSamplePeriod` | int ms | `set_period` | period thực tế |
  | `getSamplePeriod` | — | cache | int |
  | `getStatus` | — | `get_status` | object |

  Timeout ACK → phản hồi `{"error":"timeout"}`. Sau mỗi lệnh thành công publish attribute `led_state`, `sample_period_ms`.
- **REQ-G3** Phát hiện mất kết nối (F09): không có `data` quá `stale_after_s` → attribute `node_a_online=false`, giao diện hiện `stale`, ghi event. Có dữ liệu trở lại → ghi event phục hồi. Mất MQTT → vẫn lưu SQLite; (tùy chọn) đẩy bù khi kết nối lại kèm `ts`.
- **REQ-G4** Giao diện T10: 4 thẻ số đo + tuổi dữ liệu, biểu đồ lịch sử theo key, trạng thái 3 liên kết (Serial, CoreIOT, Node A), nút LED, ô chu kỳ, bảng event. Kết quả điều khiển hiển thị theo ACK.
- **REQ-G5** Không có secrets trong repo; `config.yaml` nằm trong `.gitignore`.

## 6. CoreIOT (REQ-C)

Device: `tank-monitor` (gateway đẩy dữ liệu) và `tank-bridge` (Node B, OTA).

Telemetry keys: `water_temperature_c`, `tds_ppm`, `air_temperature_c`, `air_humidity_pct`, `sample_seq`, `sensor_status`, `tds_mv`. Attributes (client): `led_state`, `sample_period_ms`, `node_a_online`, `gateway_version`. Ngưỡng (server attribute của `tank-monitor`): `tds_high_ppm`, `tds_recover_ppm`, `water_temp_high_c`, `water_temp_recover_c`, `hold_samples`.

- **REQ-C1** (T11) Dashboard tạo từ template của CoreIOT rồi tùy biến: thẻ 4 số đo, biểu đồ chuỗi thời gian, switch LED (RPC `getStateLED`/`setStateLED`), ô nhập chu kỳ, bảng alarm. Export `coreiot/dashboard.json`. Ghi rõ template gốc trong báo cáo.
- **REQ-C2** (T12) RuleChain: đọc ngưỡng từ server attribute. Tạo alarm khi vượt ngưỡng **liên tiếp ≥ `hold_samples` mẫu**, xóa alarm khi về dưới ngưỡng phục hồi (có trễ). Khi alarm tạo: gửi RPC `setStateLED(true)` làm hành động; khi xóa: `setStateLED(false)`. Logic nằm trong RuleChain, không nằm trong firmware. Export `coreiot/rulechain.json`.
- **REQ-C3** (T13) Notification thật (email hoặc kênh CoreIOT hỗ trợ) khi alarm tạo và khi phục hồi. Không gửi lặp khi alarm đang active.
- **REQ-C4** (T14) Upload firmware `tank-bridge` 1.0.1 trong OTA updates, gán cho device; lưu ảnh màn hình trạng thái và log serial trước/sau.
- **REQ-C5** Thiết lập "inactivity timeout" cho `tank-monitor` để CoreIOT tự báo mất kết nối (bổ trợ F09).

## 7. Đo đạc (REQ-T) — chi tiết cách đo nằm trong `checklist.md`

- **REQ-T1** TDS: so với dung dịch chuẩn/bút đo tham chiếu; mỗi mẫu đo ≥10 lần → trung bình, min, max, sai số.
- **REQ-T2** ESP-NOW: ≥300 gói ở ≥2 khoảng cách → tỉ lệ mất (theo `seq_gaps`), RSSI nếu có.
- **REQ-T3** Độ trễ điều khiển: gateway/web → ACK, ≥20 lần → trung bình/min/max.
- **REQ-T4** Độ trễ RPC CoreIOT → ACK → phản hồi; thời gian từ vượt ngưỡng tới nhận notification.
- **REQ-T5** Kịch bản lỗi: rút SHT40, rút DS18B20, tắt Node A, rút USB Node B, ngắt mạng laptop → ghi hành vi và thời gian phục hồi.
- **REQ-T6** OTA: thời gian cập nhật, log `fw_state`, phiên bản trước/sau.
