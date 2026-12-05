// P0 — kiểm tra board: nháy NeoPixel, in MAC, tự kiểm CRC16-Modbus.
// Sẽ được thay bằng vòng lặp đo ở P1.
#include <Arduino.h>
#include <WiFi.h>

#include "config.h"
#include "tank_protocol.h"

static bool crcSelfTest() {
  // Khung đọc 2 thanh ghi của SHT40 theo tài liệu hshop: 01 03 00 00 00 02 -> CRC C4 0B.
  const uint8_t frame[] = {0x01, 0x03, 0x00, 0x00, 0x00, 0x02};
  uint16_t crc = crc16_modbus(frame, sizeof(frame));
  bool modbusOk = (crc & 0xFF) == 0xC4 && (crc >> 8) == 0x0B;

  // Gói ESP-NOW: seal rồi check phải đúng; sửa 1 byte thì phải sai.
  DataPacket p{};
  p.type = MSG_DATA;
  p.seq = 42;
  proto_seal(&p, sizeof(p));
  bool sealOk = proto_check(&p, sizeof(p), MSG_DATA);
  p.seq ^= 1;
  bool tamperRejected = !proto_check(&p, sizeof(p), MSG_DATA);

  Serial.printf("CRC modbus=%04X (%s), seal/check=%s, tamper rejected=%s\n", crc,
                modbusOk ? "OK" : "FAIL", sealOk ? "OK" : "FAIL", tamperRejected ? "OK" : "FAIL");
  return modbusOk && sealOk && tamperRejected;
}

void setup() {
  Serial.begin(115200);
  delay(1500);  // chờ USB-CDC sẵn sàng để không mất dòng đầu
  WiFi.mode(WIFI_STA);
  Serial.println("\n=== Node A (YoloUNO) P0 ===");
  Serial.printf("Packet sizes: data=%u cmd=%u ack=%u\n", (unsigned)sizeof(DataPacket),
                (unsigned)sizeof(CmdPacket), (unsigned)sizeof(AckPacket));
  crcSelfTest();
}

void loop() {
  static uint32_t last = 0;
  static bool on = false;
  if (millis() - last >= 1000) {
    last = millis();
    on = !on;
    neopixelWrite(PIN_RGB_LED, 0, on ? 20 : 0, 0);  // xanh lá mờ
    Serial.printf("MAC STA: %s  uptime=%lu ms\n", WiFi.macAddress().c_str(), (unsigned long)millis());
  }
}
