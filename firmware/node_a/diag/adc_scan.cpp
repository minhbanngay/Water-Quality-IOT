// Chẩn đoán: in điện áp (mV) của mọi chân ADC1 (GPIO1..10) mỗi giây.
// Dùng để tìm dây Analog của TDS đang thực sự nằm ở chân nào. Nạp: pio run -e adc_scan -t upload
#include <Arduino.h>

void setup() {
  Serial.begin(115200);
  analogReadResolution(12);
  for (int pin = 1; pin <= 10; ++pin) analogSetPinAttenuation(pin, ADC_11db);
}

void loop() {
  Serial.print("ADC mV:");
  for (int pin = 1; pin <= 10; ++pin) Serial.printf(" G%d=%4u", pin, analogReadMilliVolts(pin));
  Serial.println();
  delay(1000);
}
