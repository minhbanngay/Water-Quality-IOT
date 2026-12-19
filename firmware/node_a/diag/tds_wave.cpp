// Chẩn đoán: xem dạng tín hiệu trên chân TDS (GPIO1).
// Mỗi giây: 2 cửa sổ lấy mẫu (nhanh ~5 ms và chậm 500 ms) -> min / max / trung bình / số mẫu > 50 mV.
// Nạp: pio run -e tds_wave -t upload
#include <Arduino.h>

static const int PIN = 1;
static const int N = 500;
static uint16_t buf[N];

static void report(const char* name) {
  uint32_t sum = 0, above = 0;
  uint16_t mn = 65535, mx = 0;
  for (int i = 0; i < N; ++i) {
    sum += buf[i];
    if (buf[i] < mn) mn = buf[i];
    if (buf[i] > mx) mx = buf[i];
    if (buf[i] > 50) ++above;
  }
  Serial.printf("%s min=%4u max=%4u avg=%4lu >50mV=%3lu/%d |", name, mn, mx, (unsigned long)(sum / N),
                (unsigned long)above, N);
}

void setup() {
  Serial.begin(115200);
  analogReadResolution(12);
  analogSetPinAttenuation(PIN, ADC_11db);
}

void loop() {
  for (int i = 0; i < N; ++i) buf[i] = analogReadMilliVolts(PIN);  // liên tục, ~5 ms
  report("fast");
  for (int i = 0; i < N; ++i) {  // cách nhau 1 ms, 500 ms
    buf[i] = analogReadMilliVolts(PIN);
    delayMicroseconds(1000);
  }
  report(" slow");
  Serial.print(" first20:");
  for (int i = 0; i < 20; ++i) Serial.printf(" %u", buf[i]);
  Serial.println();
  delay(500);
}
