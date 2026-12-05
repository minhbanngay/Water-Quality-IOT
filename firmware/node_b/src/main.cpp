// P0 — kiểm tra board: nháy LED GPIO2, in MAC, tự kiểm CRC16-Modbus.
// Sẽ được thay bằng cầu nối ESP-NOW <-> Serial ở P2/P3.
#include <Arduino.h>
#include <WiFi.h>

#include "config.h"
#include "tank_protocol.h"

static bool crcSelfTest() {
  const uint8_t frame[] = {0x01, 0x03, 0x00, 0x00, 0x00, 0x02};  // mong đợi CRC C4 0B
  uint16_t crc = crc16_modbus(frame, sizeof(frame));
  bool modbusOk = (crc & 0xFF) == 0xC4 && (crc >> 8) == 0x0B;

  CmdPacket c{};
  c.type = MSG_CMD;
  c.cmd_id = 7;
  c.cmd = CMD_SET_LED;
  c.arg = 1;
  proto_seal(&c, sizeof(c));
  bool sealOk = proto_check(&c, sizeof(c), MSG_CMD);
  bool wrongTypeRejected = !proto_check(&c, sizeof(c), MSG_ACK);

  Serial.printf("# CRC modbus=%04X (%s), seal/check=%s, wrong type rejected=%s\n", crc,
                modbusOk ? "OK" : "FAIL", sealOk ? "OK" : "FAIL", wrongTypeRejected ? "OK" : "FAIL");
  return modbusOk && sealOk && wrongTypeRejected;
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_STATUS_LED, OUTPUT);
  WiFi.mode(WIFI_STA);
  delay(200);
  Serial.println("\n# === Node B (ESP32 bridge) P0, fw " FW_VERSION " ===");
  Serial.printf("# Packet sizes: data=%u cmd=%u ack=%u\n", (unsigned)sizeof(DataPacket),
                (unsigned)sizeof(CmdPacket), (unsigned)sizeof(AckPacket));
  crcSelfTest();
}

void loop() {
  static uint32_t last = 0;
  static bool on = false;
  if (millis() - last >= 1000) {
    last = millis();
    on = !on;
    digitalWrite(PIN_STATUS_LED, on);
    // Dòng log bắt đầu bằng '#' theo quy ước Serial (spec §4) để gateway bỏ qua.
    Serial.printf("# MAC STA: %s  uptime=%lu ms\n", WiFi.macAddress().c_str(), (unsigned long)millis());
  }
}
