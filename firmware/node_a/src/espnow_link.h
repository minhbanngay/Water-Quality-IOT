// ESP-NOW phía Node A: gửi dữ liệu, nhận lệnh, gửi ACK, tự dò kênh. Hợp đồng: docs/spec.md §2.
#pragma once
#include <stdint.h>

#include "tank_protocol.h"

bool link_begin(const uint8_t peer_mac[6], uint8_t channel_hint);
bool link_send_data(DataPacket* pkt);     // seal + gửi; trả kết quả (MAC-ACK) của lần gửi trước
bool link_poll_command(CmdPacket* out);   // lấy lệnh từ hàng đợi do recv callback nạp
bool link_send_ack(AckPacket* ack);       // seal + gửi
uint8_t link_scan_channel();              // dò kênh 1..13; 0 nếu không thấy Node B
uint8_t link_channel();
void link_set_channel(uint8_t ch);       // đổi kênh theo gói SYNC_CHANNEL của Node B
uint32_t link_fail_count();               // số lần gửi thất bại liên tiếp
