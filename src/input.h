// ============ 键盘输入抽象 ============
#pragma once
#include <Arduino.h>

struct KeyEvt {
  bool left = false, right = false, up = false, down = false;
  bool ok = false, back = false, space = false, del = false;
  char ch = 0;      // 普通字符
  bool any = false; // 本帧是否有事件
};

void inputBegin();
// 每帧调用一次；有事件返回 true
bool inputPoll(KeyEvt& e);
uint32_t lastEventMs();   // 最近一次按键的时间（用于自动息屏）
