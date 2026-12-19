// Giao thức ESP-NOW dùng chung cho Node A (YoloUNO) và Node B (ESP32 bridge).
// Hợp đồng: docs/spec.md §1. Đổi gì ở đây phải sửa spec trước.
#pragma once
#include <stddef.h>
#include <stdint.h>

// v2 (18/12): bỏ SHT40 nên đổi ý nghĩa status. Tăng version để Node A/Node B lệch phiên bản thì gói bị loại
// ngay (rx_bad tăng) thay vì hiểu sai bit trạng thái. Hai node phải nạp cùng lúc.
#define TANK_PROTO_VERSION 2

enum MsgType : uint8_t { MSG_DATA = 1, MSG_CMD = 2, MSG_ACK = 3 };
enum CmdCode : uint8_t {
  CMD_SET_PERIOD = 1,
  CMD_GET_STATUS = 2,
  CMD_SET_LED = 3,
  CMD_SET_TDS_K = 4,
  CMD_SYNC_CHANNEL = 5,  // B -> A mỗi 10 s, cmd_id = 0, arg = kênh của Node B, không ACK
};
enum AckResult : uint8_t { ACK_OK = 0, ACK_BAD_ARG = 1, ACK_UNKNOWN_CMD = 2, ACK_BUSY = 3 };
// Bit 2 và 5 từng dành cho SHT40 (đã bỏ): để trống, không dùng lại, giữ nguyên giá trị các bit còn lại
// để dữ liệu cũ trong SQLite vẫn đọc đúng.
enum StatusBit : uint8_t {
  ST_DS18B20_ERR = 1 << 0,
  ST_TDS_ERR = 1 << 1,
  ST_TDS_UNCOMPENSATED = 1 << 3,
  ST_DHT20_ERR = 1 << 4,
  // Nhiệt độ nước là giá trị mô phỏng vì DS18B20 hỏng (REQ-A8). Chỉ thêm bit mới nên không cần tăng version.
  ST_WATER_SIM = 1 << 6,
};

// Trường air_* (nhiệt độ/độ ẩm không khí, từ DHT20) hợp lệ khi DHT20 đọc được.
inline bool proto_air_valid(uint8_t status) { return !(status & ST_DHT20_ERR); }

// packed + kiểu cố định độ rộng: hai họ chip (ESP32 và ESP32-S3) đều little-endian,
// nên cùng một struct cho ra cùng chuỗi byte. static_assert bên dưới bắt lỗi nếu trình biên dịch chèn padding.
struct __attribute__((packed)) DataPacket {  // A -> B
  uint8_t ver, type;        // TANK_PROTO_VERSION, MSG_DATA
  uint16_t seq;             // tăng 1 mỗi mẫu, quay vòng
  uint32_t uptime_ms;       // millis() của Node A
  int16_t water_temp_c100;  // °C x 100
  uint16_t tds_ppm_x10;     // ppm x 10
  uint16_t tds_mv;          // điện áp ADC đã lọc (debug)
  int16_t air_temp_c10;     // °C x 10
  uint16_t air_rh_x10;      // %RH x 10
  uint8_t status;           // StatusBit; bit lỗi = 1 thì trường tương ứng không hợp lệ
  uint8_t led;              // trạng thái LED thực tế 0/1
  uint32_t period_ms;       // chu kỳ đo hiện hành
  uint16_t crc;             // CRC16-Modbus của mọi byte trước nó
};

struct __attribute__((packed)) CmdPacket {  // B -> A
  uint8_t ver, type;
  uint16_t cmd_id;
  uint8_t cmd, reserved;
  int32_t arg;
  uint16_t crc;
};

struct __attribute__((packed)) AckPacket {  // A -> B
  uint8_t ver, type;
  uint16_t cmd_id;
  uint8_t cmd, result;
  int32_t value;
  uint16_t crc;
};

static_assert(sizeof(DataPacket) == 26 && sizeof(CmdPacket) == 12 && sizeof(AckPacket) == 12,
              "packet size");

// CRC16-Modbus (đa thức 0xA001 đảo bit, khởi tạo 0xFFFF). Dùng chung cho khung Modbus RTU và gói ESP-NOW.
uint16_t crc16_modbus(const uint8_t* data, size_t len);

// Ghi ver và CRC (little-endian, 2 byte cuối) vào gói. len = sizeof(gói).
void proto_seal(void* pkt, size_t len);

// Kiểm tra độ dài tối thiểu, version, type và CRC.
bool proto_check(const void* pkt, size_t len, MsgType expected);
