#include "led.h"

#include <Arduino.h>

#include "config.h"

static bool s_on = false;

void led_begin() { led_set(false); }

void led_set(bool on) {
  s_on = on;
  // neopixelWrite có sẵn trong Arduino-ESP32 (dùng RMT), không cần thư viện NeoPixel.
  neopixelWrite(PIN_RGB_LED, 0, on ? 40 : 0, 0);
}

bool led_get() { return s_on; }
