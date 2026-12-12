#include <M5Unified.h>
#include <M5Cardputer.h>
#include <SD.h>
#include "config.h"
#include "ui.h"
#include "input.h"
#include "sound.h"
#include "net.h"
#include "apps.h"

static const char* MENU_NAME[8] = {
  "时间", "音乐", "网络", "遥控器", "易数", "游戏", "天气", "聊天"
};

const AppDef APPS[] = {
  {"时间",   UI::IC_TIME,    AppTime::enter,    AppTime::loop},
  {"音乐",   UI::IC_MUSIC,   AppMusic::enter,   AppMusic::loop},
  {"网络",   UI::IC_NET,     AppWifi::enter,    AppWifi::loop},
  {"遥控器", UI::IC_REMOTE,  AppIr::enter,      AppIr::loop},
  {"易数",   UI::IC_ICHING,  AppIChing::enter,  AppIChing::loop},
  {"游戏",   UI::IC_GAME,    AppGames::enter,   AppGames::loop},
  {"天气",   UI::IC_WEATHER, AppWeather::enter, AppWeather::loop},
  {"聊天",   UI::IC_CHAT,    AppChat::enter,    AppChat::loop},
  {"文件",   UI::IC_FILE,    AppFiles::enter,   AppFiles::loop},
};
const uint8_t APP_COUNT_N = 9;

static bool s_sd = false;
bool sdReady() { return s_sd; }

void uiWaitMs(uint32_t ms) {
  uint32_t t0 = millis();
  while (millis() - t0 < ms) {
    delay(10);
  }
}

// ---------- 简易文本输入 ----------
bool uiInputText(const char* title, const char* hint, String& out, int maxLen) {
  out = "";
  KeyEvt e;
  while (true) {
    UI::starfield(millis());
    UI::title(title);
    if (hint) UI::t12(8, 22, hint, UI::C_DIM);
    // 输入框
    UI::c().drawRect(8, 42, 224, 22, UI::C_WHITE);
    UI::c().fillRect(9, 43, 222, 20, 0x18E3);
    UI::t16(12, 45, out.length() ? out.c_str() : "_", UI::C_YELLOW);
    UI::statusBar("Enter 确认   Del 删除   Opt 取消");
    UI::push();

    if (!inputPoll(e)) { delay(10); continue; }
    if (e.ok) return true;
    if (e.back) return false;
    if (e.del) { if (out.length()) out.remove(out.length() - 1); Sound::key(); continue; }
    if (e.ch) {
      if ((int)out.length() < maxLen) out += e.ch;
      Sound::key();
    } else if (e.space) {
      if ((int)out.length() < maxLen) out += ' ';
      Sound::key();
    }
  }
}

// ================= 开机画面 =================
static void drawBootFrame(int pct) {
  UI::starfield(millis());
  UI::window(12, 34, 216, 68, "ADV PocketOS");
  UI::c().setTextColor(UI::C_NAVY);
  UI::c().setFont(&fonts::efontCN_12);
  UI::tCenter(40, "PocketOS 1.0", UI::C_NAVY, 12);
  // 进度条
  int x = 24, y = 66, w = 192, h = 14;
  UI::c().drawRect(x, y, w, h, UI::C_WHITE);
  UI::c().fillRect(x + 1, y + 1, w - 2, h - 2, UI::C_GRAY);
  UI::c().fillRect(x + 2, y + 2, (w - 4) * pct / 100, h - 4, UI::C_NAVY);
  char buf[24];
  snprintf(buf, sizeof(buf), "%d%%", pct);
  UI::tCenter(86, buf, UI::C_WHITE, 12);
  UI::push();
}

static void bootSequence() {
  for (int p = 0; p <= 100; p += 2) {
    drawBootFrame(p);
    delay(22);
  }
  drawBootFrame(100);
  delay(300);
}

// ================= 主菜单 =================
static int s_cur = 0;

static void drawMenu() {
  UI::starfield(millis());
  UI::title("ADV PocketOS");

  // 右上角：电量 + WiFi
  char st[16];
  int bat = M5.Power.getBatteryLevel();
  snprintf(st, sizeof(st), "%d%%", bat);
  int tw = UI::textW(st, 12);
  UI::wifiIcon(SCREEN_W - tw - 20, 2, Net::online());   // 绿=已联网 灰+斜杠=断网
  UI::t12(SCREEN_W - tw - 4, 1, st, UI::C_WHITE);

  int page = s_cur / MENU_PER_PAGE;
  for (int i = 0; i < MENU_PER_PAGE; i++) {
    int idx = page * MENU_PER_PAGE + i;
    if (idx >= APP_COUNT_N) break;
    int cx = 48 + i * 72;
    bool sel = (idx == s_cur);
    UI::icon(APPS[idx].icon, cx, 62, sel, sel ? 1.0f : 0.85f);
    int w = UI::textW(APPS[idx].name, 16);
    UI::t16(cx - w / 2, 92, APPS[idx].name, sel ? UI::C_YELLOW : UI::C_WHITE);
  }

  // 页码点
  int pages = (APP_COUNT_N + MENU_PER_PAGE - 1) / MENU_PER_PAGE;
  int totalW = pages * 10;
  for (int p = 0; p < pages; p++) {
    int x = (SCREEN_W - totalW) / 2 + p * 10;
    if (p == page) UI::c().fillRect(x, 113, 6, 4, UI::C_CYAN);
    else           UI::c().drawRect(x, 113, 6, 4, UI::C_DIM);
  }

  UI::statusBar("← → 选择    Enter 打开    Opt 返回");
  UI::push();
}

static void openApp(int idx) {
  Sound::ok();
  APPS[idx].enter();
  // 注意：这里不能自己再调 inputPoll——键盘是边沿触发，
  // 外层读一次就把事件消费了，应用内部再读永远为空（方向键/退出失灵的真因）。
  while (APPS[idx].loop()) {
    delay(12);
  }
  drawMenu();
}

// ================= setup / loop =================
void setup() {
  auto cfg = M5.config();
  cfg.fallback_board = m5::board_t::board_M5CardputerADV;   // 关键：强制认成 ADV，否则键盘走老款 GPIO 路径
  cfg.internal_imu = true;
  cfg.internal_spk = true;
  cfg.internal_mic = false;
  M5.begin(cfg);
  M5Cardputer.begin(cfg, true);   // 第二参数=true 启用键盘
  Serial.begin(115200);

  UI::init();
  Sound::begin();
  inputBegin();

  // SD
  SPI.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
  s_sd = SD.begin(PIN_SD_CS, SPI, SD_FREQ);
  Serial.printf("SD: %s\n", s_sd ? "ok" : "fail");

  bootSequence();
  Sound::bootJingle();

  Net::begin();
  drawMenu();
}

void loop() {
  KeyEvt e;
  if (inputPoll(e)) {
    if (e.left) {
      s_cur = (s_cur + APP_COUNT_N - 1) % APP_COUNT_N;
      Sound::key();
      drawMenu();
    } else if (e.right) {
      s_cur = (s_cur + 1) % APP_COUNT_N;
      Sound::key();
      drawMenu();
    } else if (e.ok) {
      openApp(s_cur);
    } else if (e.back) {
      // 顶层无返回
    }
  }
  delay(15);
}
