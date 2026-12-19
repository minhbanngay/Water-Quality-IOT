// Chẩn đoán DS18B20: tách lỗi dây nguồn/tín hiệu với lỗi phía đầu dò. Nạp: pio run -e ds18b20_scan -t upload
// Cách đọc:
//   high=0, pullup=200        -> không thấy kéo lên ngoài, kiểm tra dây S và nguồn module
//   high=0, pullup=0          -> đường S vẫn thấp dù đã kéo lên trong chip, kiểm tra chạm GND hoặc tải
//   high=200/200, presence=0  -> có mức cao nhưng không ai trả lời: kiểm tra GND, domino, đầu dò
//   up/down (mV) chỉ dành cho GPIO1..10. GPIO38 không có ADC, xem các phép thử số bên dưới.
//   ext-high                   -> các chân header đang bị module ngoài kéo lên (tìm dây S cắm nhầm chân)
//   drive-low ok=0/20          -> chân S không kéo được dây xuống thấp
//   presence = 1, crc sai      -> có cảm biến nhưng tiếp xúc kém / nhiễu
#include <Arduino.h>
#include <OneWire.h>
#include <driver/adc.h>
#include <driver/rtc_io.h>
#include "../src/config.h"

static constexpr uint8_t PIN = PIN_DS18B20;
static OneWire wire(PIN);

// Chân header YoloUNO: A0-A3, D2-D13, SDA/SCL.
static const uint8_t HEADER[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 17, 18, 21, 38, 47, 48, 11, 12};

// Đọc mV của GPIO1..10 (ADC1_CH0..9) khi bật kéo lên hoặc kéo xuống. analogRead() chuyển chân sang RTC mux
// và tắt điện trở kéo, nên gọi nó trước rồi bật điện trở kéo của RTC (không phải của GPIO) và đọc thô.
static int pulled_mv(uint8_t pin, bool up) {
  analogReadMilliVolts(pin);
  gpio_num_t g = gpio_num_t(pin);
  if (up) { rtc_gpio_pulldown_dis(g); rtc_gpio_pullup_en(g); } else { rtc_gpio_pullup_dis(g); rtc_gpio_pulldown_en(g); }
  delay(5);
  int sum = 0;
  for (int i = 0; i < 16; ++i) sum += adc1_get_raw(adc1_channel_t(pin - 1));
  rtc_gpio_pullup_dis(g); rtc_gpio_pulldown_dis(g);
  return sum / 16 * 3100 / 4095;
}

void setup() {
  Serial.begin(115200);
  adc1_config_width(ADC_WIDTH_BIT_12);
}

void loop() {
  // Điện trở kéo xuống trong chip (~45k) thắng chân thả nổi nhưng thua điện trở kéo lên của module.
  pinMode(PIN, INPUT_PULLDOWN);
  delay(20);
  int high = 0;
  for (int i = 0; i < 200; ++i) { high += digitalRead(PIN); delayMicroseconds(100); }
  // Chỉ dùng kéo lên yếu để phân biệt chân hở với đường S bị giữ thấp.
  pinMode(PIN, INPUT_PULLUP);
  delay(2);
  int pullup = 0;
  for (int i = 0; i < 200; ++i) { pullup += digitalRead(PIN); delayMicroseconds(100); }
  pinMode(PIN, INPUT_PULLDOWN);
  delay(2);
  Serial.printf("DS18B20 GPIO%u | ", PIN);
  Serial.printf("pullup=%d/200 | ", pullup);
  if (PIN >= 1 && PIN <= 10) Serial.printf("idle=%u mV | ", analogReadMilliVolts(PIN));

  Serial.print("up/down mV:");
  for (uint8_t p = 1; p <= 10; ++p) {
    int u = pulled_mv(p, true), d = pulled_mv(p, false);
    Serial.printf(" G%u=%d/%d", p, u, d);
    pinMode(p, INPUT);
  }
  Serial.print(" | ");
  // Kiểu 1-Wire: chỉ kéo xuống, rồi thả cho điện trở kéo lên đưa dây về cao.
  int low_ok = 0, rise_ok = 0;
  for (int i = 0; i < 20; ++i) {
    pinMode(PIN, OUTPUT_OPEN_DRAIN);
    digitalWrite(PIN, LOW);
    delayMicroseconds(50);
    low_ok += digitalRead(PIN) == LOW;
    digitalWrite(PIN, HIGH);
    delayMicroseconds(50);
    rise_ok += digitalRead(PIN) == HIGH;
    delay(1);
  }
  pinMode(PIN, INPUT);
  Serial.printf("drive-low ok=%d/20 release-high ok=%d/20 | ", low_ok, rise_ok);

  Serial.print("ext-high:");
  for (uint8_t p : HEADER) {
    pinMode(p, INPUT_PULLDOWN);
    delay(2);
    if (digitalRead(p)) Serial.printf(" G%u", p);
    pinMode(p, INPUT);
  }
  Serial.print(" | ");

  int presence = 0, rom_ok = 0, crc_bad = 0;
  uint8_t rom[8] = {0};
  for (int i = 0; i < 20; ++i) {
    if (!wire.reset()) { delay(5); continue; }
    ++presence;
    uint8_t r[8];
    wire.reset_search();
    if (!wire.search(r)) continue;
    if (OneWire::crc8(r, 7) == r[7]) { ++rom_ok; memcpy(rom, r, 8); } else ++crc_bad;
  }

  float t = NAN;
  bool scratch_ok = false;
  if (wire.reset()) {
    wire.skip(); wire.write(0x44);
    delay(800);
    if (wire.reset()) {
      wire.skip(); wire.write(0xBE);
      uint8_t s[9]; for (auto& b : s) b = wire.read();
      scratch_ok = OneWire::crc8(s, 8) == s[8] && s[4] != 0;  // toàn số 0 vẫn qua CRC nên phải loại
      t = int16_t(s[1] << 8 | s[0]) / 16.0f;
    }
  }
  Serial.printf("high=%d/200 | presence=%d/20 rom_ok=%d crc_bad=%d family=%02X | scratch=%s t=%.2f\n",
                high, presence, rom_ok, crc_bad, rom[0], scratch_ok ? "ok" : "BAD", t);
  delay(200);
}
