#include "input.h"
#include "config.h"
#include <M5Cardputer.h>

// 若你的机器箭头键不触发，把下面改成 1，用 w/s 代替上下（此时文本输入里 w/s 不可用）
#define USE_LETTER_ARROWS 0

void inputBegin() {
  M5Cardputer.Keyboard.begin();
}

static uint32_t s_lastEvt = 0;
uint32_t lastEventMs() { return s_lastEvt; }

bool inputPoll(KeyEvt& e) {
  e = KeyEvt();
  s_lastEvt = millis();
  M5Cardputer.update();          // 关键：不调用它，Keyboard 状态永远不刷新
  if (!M5Cardputer.Keyboard.isChange()) return false;

  auto st = M5Cardputer.Keyboard.keysState();
  bool pressed = M5Cardputer.Keyboard.isPressed();

  if (st.enter) { e.ok = true; e.any = true; }
  if (st.del)   { e.del = true; e.any = true; }   // 退格（文本输入用）
  if (st.opt)   { e.back = true; e.any = true; }  // Opt 当返回
  if (!pressed) return e.any;

  if (st.space) { e.space = true; e.any = true; }

  for (auto kc : st.word) {
    uint8_t c = (uint8_t)kc;
    // 返回键：、／\／Backspace／Esc 都当返回
    if (c == 0x1B || c == '`' || c == 0x5C || c == 0xE3 || c == 0xA1 || c == 0x81) { e.back = true; e.any = true; continue; }
    // 方向键：ADV 有三套码（Cardputer 内部码 / HID 码 / Fn 组合字符），全收
    if (c == KEYCODE_LEFT  || c == 0x4F || c == ',') { e.left = true;  e.any = true; continue; }
    if (c == KEYCODE_RIGHT || c == 0x52 || c == '/') { e.right = true; e.any = true; continue; }
    if (c == KEYCODE_UP    || c == 0x50 || c == ';') { e.up = true;    e.any = true; continue; }
    if (c == KEYCODE_DOWN  || c == 0x51 || c == '.') { e.down = true;  e.any = true; continue; }
#if USE_LETTER_ARROWS
    if (c == 'w') { e.up = true; e.any = true; continue; }
    if (c == 's') { e.down = true; e.any = true; continue; }
    if (c == 'a') { e.left = true; e.any = true; continue; }
    if (c == 'd') { e.right = true; e.any = true; continue; }
#endif
    if (!st.alt && c >= 0x20 && c < 0x7F && c != ' ') { e.ch = (char)c; e.any = true; }   // ALT 是功能键，不输入字符
  }
  return e.any;
}
