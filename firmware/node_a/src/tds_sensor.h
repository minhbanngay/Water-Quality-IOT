// TDS Meter V1.0 (analog). Hợp đồng: docs/spec.md §2, REQ-A2.
#pragma once
#include <stdint.h>

void tds_begin(uint8_t adc_pin);
void tds_start_sampling();                                           // mở cửa sổ lấy mẫu mới, gọi đầu chu kỳ đo
void tds_poll();                                                     // gọi mỗi vòng loop; tự lấy 1 mẫu mỗi 5 ms
bool tds_sampling_done();                                            // đủ cửa sổ 795 ms
uint16_t tds_read_mv();                                              // trung bình cửa sổ, 0 nếu chưa có mẫu
uint16_t tds_peak_mv();                                              // trung bình đỉnh của 5 nhịp (chỉ ghi log để hiệu chuẩn)
float tds_compute_ppm(uint16_t mv, float water_temp_c, float k);     // hàm thuần, không đụng phần cứng
bool tds_read(float water_temp_c, float k, float* ppm, uint16_t* mv_out);  // false nếu chưa có mẫu hoặc điện áp ngoài dải module
