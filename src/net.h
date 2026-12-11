#pragma once
#include <Arduino.h>

namespace Net {
  void   begin();                                   // 读已存 WiFi 配置
  int    scan(String* out, int maxN);               // 扫描热点，返回数量
  bool   connect(const char* ssid, const char* pass);// 连接并保存
  void   save(const char* ssid, const char* pass);
  void   forget();
  String savedSsid();
  bool   online();
  bool   syncTime();                                // NTP 对时
  String get(const char* url, int timeoutMs = 9000); // HTTPS/HTTP GET，返回 body
}
