// Wi-Fi và token của Node B, lưu trong NVS để bản OTA không phải chứa bí mật. Hợp đồng: docs/spec.md §3, REQ-B6.
#pragma once

struct Credentials {
  char ssid[33];
  char pass[65];
  char token[65];
};

const Credentials& creds_load();  // bản USB: chép secrets.h vào NVS nếu khác; bản OTA: chỉ đọc NVS
