// 全局设置：亮度 / 息屏 / 按键音（存 NVS）
#pragma once
#include <Arduino.h>

namespace Settings {
  void    begin();                 // 读配置
  void    apply();                 // 应用到硬件（亮度、按键音）

  uint8_t level();                 // 亮度档 1~8
  void    setLevel(uint8_t v);
  int     brightValue();           // 实际亮度值 0~255

  uint16_t offSec();               // 自动息屏秒数，0=关闭
  void     setOffSec(uint16_t s);

  bool    keySound();
  uint8_t volume();                // 音频音量 0~255
  void    setVolume(uint8_t v);
  String  nick();                  // 聊天昵称（空=用 MAC 后四位）
  void    setNick(const String& n);
  uint8_t channel();               // 聊天频道 1~8
  void    setChannel(uint8_t c);
  void    setKeySound(bool on);

  const char* version();
}
