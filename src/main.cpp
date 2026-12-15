#include <M5Unified.h>
#include <M5Cardputer.h>
#include <SD.h>
#include "config.h"
#include "ui.h"
#include "input.h"
#include "sound.h"
#include "net.h"
#include "apps.h"
#include "settings.h"
#include "voice_assist.h"

static const char* MENU_NAME[8] = {
  "时间", "音乐", "网络", "遥控器", "易数", "游戏", "天气", "聊天"
};

const AppDef APPS[] = {
  {"网络",   UI::IC_NET,     AppWifi::enter,    AppWifi::loop},
  {"聊天",   UI::IC_CHAT,    AppChat::enter,    AppChat::loop},
  {"音乐",   UI::IC_MUSIC,   AppMusic::enter,   AppMusic::loop},
  {"文件",   UI::IC_FILE,    AppFiles::enter,   AppFiles::loop},
  {"时间",   UI::IC_TIME,    AppTime::enter,    AppTime::loop},
  {"设置",   UI::IC_SET,     AppSettings::enter,AppSettings::loop},
  {"天气",   UI::IC_WEATHER, AppWeather::enter, AppWeather::loop},
  {"新闻",   UI::IC_FILE,    AppNews::enter,    AppNews::loop},
  {"股票",   UI::IC_STOCK,   AppStock::enter,   AppStock::loop},
  {"游戏",   UI::IC_GAME,    AppGames::enter,   AppGames::loop},
  {"遥控器", UI::IC_REMOTE,  AppIr::enter,      AppIr::loop},
  {"易数",   UI::IC_ICHING,  AppIChing::enter,  AppIChing::loop},
  {"步安",   UI::IC_STEP,    AppStepSafe::enter,AppStepSafe::loop},
};

const uint8_t APP_COUNT_N = 13;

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
    if (p == page) UI::c().fillRoundRect(x, 113, 8, 4, 2, UI::C_CYAN);
    else           UI::c().drawRoundRect(x, 113, 8, 4, 2, UI::C_DIM);
  }

  char foot[40];
  snprintf(foot, sizeof(foot), "← → 选择   Enter 打开   %s", FW_VERSION);
  UI::statusBar(foot);
  UI::push();
}

static bool s_scrOff = false;      // 屏幕是否已息屏（前向声明用）
static void idleTick();            // 前向声明

static void openApp(int idx) {
  if (idx == 2 && ESP.getFreeHeap() < 90 * 1024) {     // 音乐最吃内存
    UI::starfield(millis());
    UI::title("内存不足");
    UI::tCenter(56, "请重启后再打开音乐", UI::C_RED, 16);
    UI::statusBar("任意键返回");
    UI::push();
    uiWaitMs(1500);
    drawMenu();
    return;
  }
  Sound::ok();
  APPS[idx].enter();
  // 注意：这里不能自己再调 inputPoll——键盘是边沿触发，
  // 外层读一次就把事件消费了，应用内部再读永远为空（方向键/退出失灵的真因）。
  while (APPS[idx].loop()) {
    idleTick();
    if (VA::tick()) {
      if (s_scrOff) { M5.Display.setBrightness(Settings::brightValue()); s_scrOff = false; }
      int t = VA::target();
      if (t >= 0 && t < APP_COUNT_N) { idx = (uint8_t)t; APPS[idx].enter(); continue; }
      break;                      // 未识别 → 回菜单
    }
    delay(idx == 1 ? 3 : 12);     // 聊天(1)里有语音播放，轮询要更勤
  }
  if (s_scrOff) { M5.Display.setBrightness(Settings::brightValue()); s_scrOff = false; }
  drawMenu();
}

// ================= 自动息屏 =================
static void idleTick() {
  uint16_t sec = Settings::offSec();
  if (!sec) {
    if (s_scrOff) { M5.Display.setBrightness(Settings::brightValue()); s_scrOff = false; }
    return;
  }
  if (millis() - lastEventMs() > (uint32_t)sec * 1000UL) {
    if (!s_scrOff) { M5.Display.setBrightness(0); s_scrOff = true; }
  } else if (s_scrOff) {
    M5.Display.setBrightness(Settings::brightValue());
    s_scrOff = false;
  }
}

// ================= setup / loop =================
void setup() {
  auto cfg = M5.config();
  cfg.fallback_board = m5::board_t::board_M5CardputerADV;   // 关键：强制认成 ADV，否则键盘走老款 GPIO 路径
  cfg.internal_imu = true;
  cfg.internal_spk = true;
  cfg.internal_mic = true;   // 语音消息需要麦克风
  M5.begin(cfg);
  M5Cardputer.begin(cfg, true);   // 第二参数=true 启用键盘
  Serial.begin(115200);

  UI::init();
  Sound::begin();
  Settings::begin();
  Settings::apply();          // 亮度 + 按键音
  inputBegin();

  // SD
  SPI.begin(PIN_SD_SCK, PIN_SD_MISO, PIN_SD_MOSI, PIN_SD_CS);
  s_sd = SD.begin(PIN_SD_CS, SPI, SD_FREQ);
  if (!s_sd) {                       // 40MHz 不兼容的卡自动回退
    SD.end();
    delay(50);
    s_sd = SD.begin(PIN_SD_CS, SPI, 20000000UL);
  }
  Serial.printf("SD: %s\n", s_sd ? "ok" : "fail");

  bootSequence();
  Sound::bootJingle();

  Net::begin();
  VA::init();
  drawMenu();
}

void loop() {
  idleTick();
  if (VA::tick()) {
    if (s_scrOff) { M5.Display.setBrightness(Settings::brightValue()); s_scrOff = false; }
    int t = VA::target();
    if (t >= 0 && t < APP_COUNT_N) { s_cur = t; openApp(s_cur); }
    return;
  }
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
