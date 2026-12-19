// SHT40-PVC-RS485 qua Modbus RTU. Hợp đồng: docs/spec.md §2, REQ-A3.
#pragma once
#include "modbus_rtu.h"

bool sht40_begin();
ModbusResult sht40_read(float* air_temp_c, float* air_rh);
