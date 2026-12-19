#include "tds_sensor.h"

#include <Arduino.h>

static uint8_t s_pin = 0;

static uint32_t s_sum = 0;
static uint16_t s_count = 0;
static uint32_t s_window_start_ms = 0;
static uint32_t s_last_sample_ms = 0;
static constexpr uint8_t PULSES = 5;
static uint16_t s_peak[PULSES] = {0};

// Đầu ra module không phẳng mà đập theo chu kỳ 159 ms (đo 19/12: 63..745 mV). Đo nhanh trong vài ms thì
// số đọc tùy vào việc trúng đỉnh hay đáy; trung bình đúng số nguyên chu kỳ thì phần dao động triệt tiêu.
static constexpr uint32_t PULSE_MS = 159;
static constexpr uint32_t WINDOW_MS = PULSES * PULSE_MS;  // 795 ms, gần bằng 750 ms chờ DS18B20 nên không kéo dài chu kỳ
static constexpr uint32_t SAMPLE_EVERY_MS = 5;       // ~32 mẫu mỗi chu kỳ
static constexpr uint16_t MV_NEAR_ZERO = 5;     // dưới mức này coi như 0 ppm (nước cất hoặc đầu dò khô)
static constexpr uint16_t MV_MAX_VALID = 2400;  // module ra tối đa ~2,3 V; vượt thì nghi lỗi dây/nguồn

void tds_begin(uint8_t adc_pin) {
  s_pin = adc_pin;
  analogReadResolution(12);
  // 11 dB cho dải đo tới ~3,1 V, phủ được đầu ra 0–2,3 V của module.
  analogSetPinAttenuation(adc_pin, ADC_11db);
}

void tds_start_sampling() {
  s_sum = 0;
  s_count = 0;
  for (uint16_t& p : s_peak) p = 0;
  s_window_start_ms = millis();
  s_last_sample_ms = s_window_start_ms - SAMPLE_EVERY_MS;  // lấy mẫu đầu tiên ngay
}

void tds_poll() {
  uint32_t now = millis();
  if (now - s_window_start_ms >= WINDOW_MS) return;
  if (now - s_last_sample_ms < SAMPLE_EVERY_MS) return;
  s_last_sample_ms = now;
  // analogReadMilliVolts dùng hệ số hiệu chuẩn eFuse của chip, chính xác hơn tự nhân VREF/4095.
  uint16_t mv = analogReadMilliVolts(s_pin);
  s_sum += mv;
  ++s_count;
  uint16_t& peak = s_peak[(now - s_window_start_ms) / PULSE_MS];  // < PULSES vì đã chặn WINDOW_MS ở trên
  if (mv > peak) peak = mv;
}

bool tds_sampling_done() { return millis() - s_window_start_ms >= WINDOW_MS; }

uint16_t tds_read_mv() { return s_count ? uint16_t((s_sum + s_count / 2) / s_count) : 0; }

uint16_t tds_peak_mv() {
  uint32_t sum = 0;
  for (uint16_t p : s_peak) sum += p;
  return uint16_t((sum + PULSES / 2) / PULSES);
}

float tds_compute_ppm(uint16_t mv, float water_temp_c, float k) {
  if (mv < MV_NEAR_ZERO) return 0.0f;
  float v = mv / 1000.0f;
  // Bù nhiệt: độ dẫn điện tăng ~2 %/°C, quy điện áp về 25 °C.
  float vc = v / (1.0f + 0.02f * (water_temp_c - 25.0f));
  // Đường cong bậc 3 (ra EC µS/cm) và hệ số 0,5 (EC -> TDS) theo code mẫu DFRobot SEN0244.
  // k = hệ số hiệu chuẩn bằng dung dịch chuẩn, mặc định 1,0.
  float ppm = (133.42f * vc * vc * vc - 255.86f * vc * vc + 857.39f * vc) * 0.5f * k;
  return ppm < 0.0f ? 0.0f : ppm;
}

bool tds_read(float water_temp_c, float k, float* ppm, uint16_t* mv_out) {
  uint16_t mv = tds_read_mv();
  if (mv_out) *mv_out = mv;
  if (s_count == 0) return false;  // chưa đo được mẫu nào: báo lỗi, không coi là 0 ppm
  if (mv > MV_MAX_VALID) return false;
  *ppm = tds_compute_ppm(mv, water_temp_c, k);
  return true;
}
