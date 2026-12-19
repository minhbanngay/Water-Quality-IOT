// LED điều khiển = NeoPixel onboard GPIO45. Hợp đồng: docs/spec.md §2.
#pragma once

void led_begin();
void led_set(bool on);
bool led_get();
