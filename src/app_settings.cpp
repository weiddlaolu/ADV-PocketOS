// 设置：亮度 / 音量 / 息屏 / 按键音 / 昵称 / 频道 / 关于本机
#include <M5Unified.h>
#include <WiFi.h>
#include "config.h"
#include "ui.h"
#include "input.h"
#include "sound.h"
#include "net.h"
#include "apps.h"
#include "settings.h"

namespace AppSettings {

#define ROWS 4
static int  s_cur = 0;
static int  s_top = 0;
static bool s_about = false;
static const int N_ITEM = 7;

static void drawAbout() {
  UI::starfield(millis());
  UI::title("关于本机");
  char l[48];
  int y = 22;

  snprintf(l, sizeof(l), "ADV PocketOS %s", Settings::version());
  UI::t12(4, y, l, UI::C_CYAN); y += 15;

  bool netOn = Net::online();
  snprintf(l, sizeof(l), "WiFi %s", netOn ? Net::savedSsid().c_str() : "未连接");
  UI::t12(4, y, l, netOn ? UI::C_WHITE : UI::C_DIM); y += 15;

  snprintf(l, sizeof(l), "IP   %s", netOn ? WiFi.localIP().toString().c_str() : "—");
  UI::t12(4, y, l, UI::C_WHITE); y += 15;

  snprintf(l, sizeof(l), "SD   %s", sdReady() ? "已挂载" : "未挂载");
  UI::t12(4, y, l, sdReady() ? UI::C_GREEN : UI::C_RED); y += 15;

  int bat = M5.Power.getBatteryLevel();
  int mv  = (int)M5.Power.getBatteryVoltage();
  snprintf(l, sizeof(l), "电池 %d%%  %dmV", bat, mv);
  UI::t12(4, y, l, bat > 20 ? UI::C_WHITE : UI::C_RED); y += 15;

  snprintf(l, sizeof(l), "内存 %uKB", (unsigned)(ESP.getFreeHeap() / 1024));
  UI::t12(4, y, l, UI::C_DIM);

  UI::statusBar("退格 返回");
  UI::push();
}

static void itemText(int i, char* v, size_t n) {
  v[0] = 0;
  switch (i) {
    case 0: snprintf(v, n, "%d/8", Settings::level()); break;
    case 1: snprintf(v, n, "%d", (int)(Settings::volume() * 100 / 255)); break;
    case 2: {
      uint16_t s = Settings::offSec();
      if (!s) snprintf(v, n, "关"); else snprintf(v, n, "%u秒", (unsigned)s);
    } break;
    case 3: snprintf(v, n, "%s", Settings::keySound() ? "开" : "关"); break;
    case 4: snprintf(v, n, "%s", Settings::nick().length() ? Settings::nick().c_str() : "自动"); break;
    case 5: snprintf(v, n, "%d", (int)Settings::channel()); break;
    case 6: snprintf(v, n, ">"); break;
  }
}

static void draw() {
  if (s_about) { drawAbout(); return; }
  UI::starfield(millis());
  UI::title("设置");

  static const char* names[7] = {"屏幕亮度", "音乐音量", "自动息屏", "按键音", "聊天昵称", "聊天频道", "关于本机"};

  if (s_cur < s_top) s_top = s_cur;
  if (s_cur >= s_top + ROWS) s_top = s_cur - ROWS + 1;

  for (int r = 0; r < ROWS; r++) {
    int i = s_top + r;
    if (i >= N_ITEM) break;
    int y = 22 + r * 24;
    bool sel = (i == s_cur);
    if (sel) UI::c().fillRoundRect(2, y - 2, SCREEN_W - 4, 22, 4, UI::C_TEAL);
    UI::t16(8, y, names[i], sel ? UI::C_YELLOW : UI::C_WHITE);

    char v[24];
    itemText(i, v, sizeof(v));
    if (v[0]) UI::t16(SCREEN_W - UI::textW(v, 16) - 8, y, v, sel ? UI::C_YELLOW : UI::C_CYAN);
  }

  char hint[48];
  snprintf(hint, sizeof(hint), "%d/%d  ↑↓   ←→   退格", s_cur + 1, N_ITEM);
  UI::statusBar(hint);
  UI::push();
}

void enter() {
  s_cur = 0; s_top = 0; s_about = false;
  draw();
}

bool loop() {
  KeyEvt e;
  inputPoll(e);
  if (!e.any) { delay(10); return true; }

  if (s_about) {
    if (e.back || e.ok) { s_about = false; draw(); }
    return true;
  }
  if (e.back) return false;

  if (e.up)   { s_cur = (s_cur + N_ITEM - 1) % N_ITEM; Sound::key(); draw(); return true; }
  if (e.down) { s_cur = (s_cur + 1) % N_ITEM; Sound::key(); draw(); return true; }

  if (s_cur == 6) {
    if (e.ok) { s_about = true; Sound::ok(); draw(); }
    return true;
  }

  if (s_cur == 4) {
    if (e.ok) {
      String out;
      String cur = Settings::nick();
      if (uiInputText("聊天昵称", cur.length() ? cur.c_str() : "留空=自动", out, 12)) {
        Settings::setNick(out);
        Sound::ok();
      }
      draw();
    }
    return true;
  }

  int dir = e.left ? -1 : (e.right ? 1 : 0);
  if (!dir) return true;

  switch (s_cur) {
    case 0: {
      int v = (int)Settings::level() + dir;
      if (v < 1) v = 8;
      if (v > 8) v = 1;
      Settings::setLevel((uint8_t)v);
    } break;
    case 1: {
      int v = (int)Settings::volume() + dir * 16;
      if (v < 0) v = 255;
      if (v > 255) v = 0;
      Settings::setVolume((uint8_t)v);
    } break;
    case 2: {
      static const uint16_t steps[] = {0, 10, 15, 30, 60};
      int idx = 0;
      for (int i = 0; i < 5; i++) if (steps[i] == Settings::offSec()) idx = i;
      idx = (idx + dir + 5) % 5;
      Settings::setOffSec(steps[idx]);
    } break;
    case 3: Settings::setKeySound(!Settings::keySound()); break;
    case 5: {
      int c = (int)Settings::channel() + dir;
      if (c < 1) c = 8;
      if (c > 8) c = 1;
      Settings::setChannel((uint8_t)c);
    } break;
  }
  Sound::key();
  draw();
  return true;
}

}  // namespace AppSettings
