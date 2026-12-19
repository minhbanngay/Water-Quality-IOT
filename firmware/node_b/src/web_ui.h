// Web local của Node B (T07): WebServer đồng bộ cổng 80, mDNS "tank-bridge.local". Hợp đồng: docs/spec.md §3, REQ-B3.
#pragma once
#include "tank_protocol.h"

void web_begin();
void web_loop();
void web_on_ack(const AckPacket& a);  // main chuyển ACK có cmd_id >= 32768 vào đây (REQ-B2)
