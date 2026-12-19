// ESP-NOW phía Node B: nhận dữ liệu/ACK từ Node A, gửi lệnh xuống. Hợp đồng: docs/spec.md §3.
#pragma once
#include <stdint.h>

#include "tank_protocol.h"

bool bridge_begin();
bool bridge_get_latest(DataPacket* out, uint32_t* age_ms);  // false nếu chưa từng nhận gói nào
bool bridge_node_a_online();                                // tuổi dữ liệu < 3 x period_ms
bool bridge_send_cmd(uint16_t cmd_id, CmdCode cmd, int32_t arg);  // gửi lại tối đa 3 lần nếu không có MAC-ACK
bool bridge_poll_ack(AckPacket* out);

struct BridgeStats {
  uint32_t rx_ok, rx_bad, seq_gaps, tx_fail;
};
BridgeStats bridge_stats();
