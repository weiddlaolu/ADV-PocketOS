#include <M5Unified.h>
#include <WiFi.h>
#include "config.h"
#include "ui.h"
#include "input.h"
#include "sound.h"
#include "net.h"
#include "apps.h"

namespace AppWifi {

static String s_list[20];
static int s_n = 0, s_sel = 0, s_top = 0;
static String s_msg;
static bool s_scanning = false;

static void draw() {
  UI::starfield(millis());
  UI::title("网络  ·  WiFi");

  if (s_scanning) {
    UI::tCenter(52, "正在扫描…", UI::C_YELLOW, 16);
    UI::push();
    return;
  }

  // 状态行
  String st = Net::online() ? ("已连接: " + WiFi.SSID()) : String("未连接");
  UI::t12(6, 20, st.c_str(), Net::online() ? UI::C_GREEN : UI::C_DIM);

  if (s_sel < s_top) s_top = s_sel;
  if (s_sel > s_top + 3) s_top = s_sel - 3;

  for (int r = 0; r < 4; r++) {
    int i = s_top + r;
    if (i >= s_n) break;
    int y = 38 + r * 18;
    bool cur = (i == s_sel);
    if (cur) UI::c().fillRect(2, y - 1, 200, 17, UI::C_TEAL);
    UI::t12(6, y, s_list[i].c_str(), cur ? UI::C_YELLOW : UI::C_WHITE);
    if (!Net::savedSsid().compareTo(s_list[i])) UI::t12(204, y, "*", UI::C_CYAN);
  }

  UI::statusBar(s_msg.length() ? s_msg.c_str() : "↑↓ 选择  Enter 连接  Space 重扫");
  UI::push();
}

static void doScan() {
  s_scanning = true;
  draw();
  s_n = Net::scan(s_list, 20);
  s_sel = 0; s_top = 0;
  s_scanning = false;
  s_msg = s_n ? "" : "没扫到热点";
}

void enter() {
  s_msg = "";
  doScan();
  draw();
}

bool loop() {
  KeyEvt e;
  if (!inputPoll(e)) return true;

  if (e.back) return false;

  if (e.space) { doScan(); draw(); return true; }

  if (!s_n) return true;

  if (e.up)   { s_sel = (s_sel + s_n - 1) % s_n; Sound::key(); draw(); }
  else if (e.down) { s_sel = (s_sel + 1) % s_n; Sound::key(); draw(); }
  else if (e.ok) {
    String pass = "";
    if (Net::savedSsid() == s_list[s_sel] && Net::online()) {
      s_msg = "已连接"; draw(); return true;
    }
    bool ok = uiInputText("WiFi 密码", s_list[s_sel].c_str(), pass, 32);
    if (!ok) { draw(); return true; }
    // 连接中画面
    UI::starfield(millis());
    UI::title("正在连接");
    UI::tCenter(50, s_list[s_sel].c_str(), UI::C_WHITE, 16);
    UI::tCenter(72, "请稍候…", UI::C_DIM, 12);
    UI::push();
    bool okc = Net::connect(s_list[s_sel].c_str(), pass.c_str());
    if (okc) {
      Sound::ok();
      s_msg = "连接成功";
      Net::syncTime();
    } else {
      Sound::err();
      s_msg = "连接失败";
    }
    draw();
  }
  return true;
}

}  // namespace AppWifi
