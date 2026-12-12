#pragma once
#include <Arduino.h>

namespace Sound {
  void begin();
  void bootJingle();   // 开机音乐（约 3.2s）
  void key();          // 按键音（极短）
  void ok();
  void err();
  void setVolume(uint8_t v);
  void setKeyEnabled(bool on);
  bool keyEnabled();
}
