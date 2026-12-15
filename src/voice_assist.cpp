// ============================================================
// voice_assist.cpp —— 全局语音助手实现
// 本地关键词识别（MFCC 13 维 + DTW），不区分说话人
// 无 ESP-SR / 无 PSRAM / 不新增依赖库
// ------------------------------------------------------------
// 首次唤醒若没有任何模板，会自动进入"引导学习"：逐个提示，
// 每个词说一遍（约 1 秒），全部学完后才进入正常识别。
// 之后每次按 Ctrl 就是一次识别。
// ============================================================
#include "voice_assist.h"
#include "kws.h"

#include <M5Unified.h>
#include <M5Cardputer.h>
#include <Preferences.h>
#include <SPIFFS.h>

#include "ui.h"
#include "sound.h"
#include "voice.h"        // 仅用于 voice_is_recording()/voice_is_playing()

namespace VA {

// ---------------- 命令表 ----------------
// appIdx 必须对应你 main.cpp 里 APPS[] 的真实下标，改这里就行
struct Cmd { const char* word; int appIdx; };

static const Cmd CMDS[] = {
  {"网络",    0},
  {"聊天",    1},
  {"音乐",    2},
  {"文件",    3},
  {"时间",    4},
  {"设置",    5},
  {"天气",    6},
  {"新闻",    7},
  {"股票",    8},
  {"游戏",    9},
  {"遥控",   10},
  {"易数",   11},
  {"步安",   12},
};
static const int NCMD = (int)(sizeof(CMDS) / sizeof(CMDS[0]));

// 模板格式版本：录音/算法变化时 +1，旧模板自动作废重学
static const uint32_t TPL_VER = 2;

// ---------------- 状态 ----------------
static Preferences s_pref;
static bool    s_prefOk  = false;
static bool    s_fsOk    = false;
static bool    s_inited = false;
static bool    s_busy   = false;
static bool    s_ctrlPrev = false;

static int8_t  s_cur[KWS::TPL_BYTES];
static int8_t  s_ref[KWS::TPL_BYTES];

static int     s_target = -1;
static int     s_hitIdx = -1;        // recognize() 命中的命令下标
static int     s_thresh = 60;        // DTW 归一化距离阈值（×10 尺度），越小越严
static char    s_lastMsg[56] = "";

// ---------------- 模板存储（SPIFFS，13 个 × 1014 B ≈ 13KB） ----------------
static void tplPath(int i, char* out, size_t n) { snprintf(out, n, "/va/c%d.bin", i); }

static bool hasTpl(int i) {
  if (!s_fsOk) return false;
  char p[24]; tplPath(i, p, sizeof(p));
  File f = SPIFFS.open(p, "r");
  bool ok = f && f.size() == (size_t)KWS::TPL_BYTES;
  if (f) f.close();
  return ok;
}

static bool loadTpl(int i, int8_t* buf) {
  if (!s_fsOk) return false;
  char p[24]; tplPath(i, p, sizeof(p));
  File f = SPIFFS.open(p, "r");
  if (!f) return false;
  size_t n = f.read((uint8_t*)buf, KWS::TPL_BYTES);
  f.close();
  return n == (size_t)KWS::TPL_BYTES;
}

static bool saveTpl(int i, const int8_t* buf) {
  if (!s_fsOk) return false;
  char p[24]; tplPath(i, p, sizeof(p));
  File f = SPIFFS.open(p, "w");
  if (!f) return false;
  size_t n = f.write((const uint8_t*)buf, KWS::TPL_BYTES);
  f.close();
  return n == (size_t)KWS::TPL_BYTES;
}

static void clearTpl() {
  if (s_fsOk) {
    for (int i = 0; i < NCMD; i++) { char p[24]; tplPath(i, p, sizeof(p)); SPIFFS.remove(p); }
  }
  if (s_prefOk) {
    for (int i = 0; i < NCMD; i++) { char k[8]; snprintf(k, sizeof(k), "c%d", i); s_pref.remove(k); }
  }
}

static int tplCount() {
  int c = 0;
  for (int i = 0; i < NCMD; i++) if (hasTpl(i)) c++;
  return c;
}

// ---------------- 显示 ----------------
// 助手画面只画一次，不循环重绘（避免打断 App / 语音播放）
static void hint2(const char* big, const char* sub, uint16_t col) {
  UI::starfield(millis());
  UI::title("语音");
  UI::t24(8, 42, big, col);
  if (sub && sub[0]) UI::t12(8, 78, sub, UI::C_DIM);
  UI::statusBar("Ctrl 说命令");
  UI::push();
}

static void hintBig(const char* big, uint16_t col) {
  UI::starfield(millis());
  UI::title("语音");
  UI::t24(8, 56, big, col);
  UI::push();
}

// ---------------- 学习 ----------------
static bool learnOne(int i, int idx, int total) {
  char sub[48];
  snprintf(sub, sizeof(sub), "%d / %d", idx + 1, total);

  hint2("请说", CMDS[i].word, UI::C_YELLOW);
  delay(700);
  int n = 0;
  for (int attempt = 0; attempt < 2; attempt++) {
    hint2(attempt ? "再录一次" : "● 录音中", CMDS[i].word, UI::C_RED);
    n = KWS::recordAndExtract(s_cur);
    if (n > 0) break;
    if (KWS::lastRms() >= 0 && KWS::lastRms() < 25) hint2("没录到声音", "靠近麦克风再试", UI::C_RED);
    else hint2("录音失败", "检查麦克风", UI::C_RED);
    Sound::err();
    delay(700);
  }
  if (n <= 0) {
    Serial.printf("[VA] learn %s fail rms=%d\n", CMDS[i].word, KWS::lastRms());
    return false;
  }
  Serial.printf("[VA] learn %s ok rms=%d frames=%d\n", CMDS[i].word, KWS::lastRms(), n);

  hint2("处理中", nullptr, UI::C_DIM);
  if (!saveTpl(i, s_cur)) {
    hint2("保存失败", "存储空间不足", UI::C_RED);
    Sound::err();
    delay(900);
    return false;
  }
  Sound::ok();
  return true;
}

static void guideLearn() {
  int total = 0;
  for (int i = 0; i < NCMD; i++) if (!hasTpl(i)) total++;
  if (total == 0) return;

  hint2("开始学习", "每个词说一遍", UI::C_CYAN);
  delay(1100);

  int idx = 0, ok = 0;
  for (int i = 0; i < NCMD; i++) {
    if (hasTpl(i)) continue;
    if (learnOne(i, idx, total)) ok++;
    idx++;
    if (idx < total) delay(250);
  }

  if (ok == 0) {
    hint2("学习失败", "没录到声音，按 Ctrl 重来", UI::C_RED);
    Sound::err();
    delay(1200);
    return;
  }
  char done[40];
  snprintf(done, sizeof(done), "%d / %d 已学会", ok, total);
  hint2("学习完成", done, UI::C_GREEN);
  Sound::ok();
  delay(1200);
}

// ---------------- 识别 ----------------
static bool recognize() {
  hint2("聆听中", "请说命令", UI::C_CYAN);
  delay(200);

  int n = KWS::recordAndExtract(s_cur);
  if (n <= 0) {
    hint2(KWS::lastRms() < 25 ? "没听到声音" : "录音失败", "靠近麦克风再说", UI::C_RED);
    Serial.printf("[VA] rec fail rms=%d\n", KWS::lastRms());
    Sound::err();
    delay(700);
    return false;
  }

  hintBig("识别中", UI::C_DIM);

  int best = 32000, bi = -1;
  for (int i = 0; i < NCMD; i++) {
    if (!loadTpl(i, s_ref)) continue;
    int d = KWS::dtwDistance(s_cur, n, s_ref, KWS::TPL_FR);
    if (d < best) { best = d; bi = i; }
  }

  char sub[52];
  if (bi < 0) {
    hint2("没有模板", "回菜单重新学习", UI::C_RED);
    Sound::err();
    delay(900);
    return false;
  }

  if (best > s_thresh) {
    snprintf(sub, sizeof(sub), "像「%s」但差太多 d=%d", CMDS[bi].word, best);
    hint2("未识别", sub, UI::C_RED);
    snprintf(s_lastMsg, sizeof(s_lastMsg), "未识别 %s d=%d", CMDS[bi].word, best);
    Sound::err();
    delay(700);
    return false;
  }

  snprintf(sub, sizeof(sub), "距离 %d / 阈值 %d", best, s_thresh);
  hint2(CMDS[bi].word, sub, UI::C_GREEN);
  Serial.printf("[VA] best=%s d=%d frames=%d rms=%d\n", CMDS[bi].word, best, n, KWS::lastRms());
  snprintf(s_lastMsg, sizeof(s_lastMsg), "%s d=%d", CMDS[bi].word, best);
  s_hitIdx = bi;
  Sound::ok();
  delay(400);
  return true;
}

// ---------------- 对外 ----------------
bool init() {
  if (s_inited) return true;
  s_fsOk = SPIFFS.begin(true);         // 首次自动格式化 2MB spiffs 分区
  s_prefOk = s_pref.begin("vcmd", false);
  if (s_prefOk) {
    uint32_t tv = s_pref.getUInt("tv", 0);
    if (tv != TPL_VER) {
      clearTpl();
      s_pref.putUInt("tv", TPL_VER);
      Serial.printf("[VA] tpl reset old=%u -> %u\n", (unsigned)tv, (unsigned)TPL_VER);
    }
  }
  bool ok = KWS::begin() && s_fsOk;
  s_inited = ok;
  Serial.printf("[VA] init kws=%d nvs=%d tpl=%d heap=%u\n",
                (int)ok, (int)s_prefOk, tplCount(), (unsigned)ESP.getFreeHeap());
  return ok;
}

bool busy() { return s_busy; }
int  target() { return s_target; }

bool tick() {
  M5Cardputer.update();                      // 保证 keysState 是最新的
  bool ctrl = M5Cardputer.Keyboard.keysState().ctrl;

  // 只在上升沿触发一次
  if (!ctrl) { s_ctrlPrev = false; return false; }
  if (s_ctrlPrev) return false;
  s_ctrlPrev = true;

  Serial.printf("[VA] ctrl inited=%d tpl=%d heap=%u\n", (int)s_inited, tplCount(), (unsigned)ESP.getFreeHeap());
  if (!s_inited) {
    hint2("语音不可用", "初始化失败", UI::C_RED);
    Sound::err();
    delay(1200);
    return true;
  }

  // 音频忙：语音消息正在录/放，不抢占 I2S
  if (voice_is_recording() || voice_is_playing()) {
    hint2("语音忙", "等语音结束再说", UI::C_YELLOW);
    Sound::err();
    delay(800);
    s_target = -1;
    return true;
  }

  s_busy = true;
  s_target = -1;
  s_hitIdx = -1;

  // 第一次：没有模板时先确认，避免每次 Ctrl 都自动走 13 个词
  if (tplCount() == 0) {
    hint2("未学习", "Enter 开始学习   ` 取消", UI::C_YELLOW);
    bool go = false;
    uint32_t t0 = millis();
    while (millis() - t0 < 15000) {
      M5Cardputer.update();
      if (M5Cardputer.Keyboard.isChange() && M5Cardputer.Keyboard.isPressed()) {
        auto st = M5Cardputer.Keyboard.keysState();
        if (st.enter) { go = true; break; }
        if (st.opt) break;
      }
      delay(20);
    }
    if (go) guideLearn();
    s_busy = false;
    return true;             // 学完回菜单，不跳转
  }

  bool hit = recognize();
  s_busy = false;

  if (!hit) {
    // 没认出来：给一个重学的入口（Enter = 清模板重学，` = 返回）
    hint2("没认出来", "Enter 重学   ` 返回", UI::C_YELLOW);
    uint32_t t0 = millis();
    while (millis() - t0 < 6000) {
      M5Cardputer.update();
      if (M5Cardputer.Keyboard.isChange() && M5Cardputer.Keyboard.isPressed()) {
        auto st = M5Cardputer.Keyboard.keysState();
        if (st.enter) { clearTpl(); guideLearn(); break; }
        if (st.opt) break;
      }
      delay(20);
    }
    return true;
  }

  if (hit && s_hitIdx >= 0 && s_hitIdx < NCMD) {
    s_target = CMDS[s_hitIdx].appIdx;
    Serial.printf("[VA] hit %s -> app %d heap=%u\n",
                  CMDS[s_hitIdx].word, s_target, (unsigned)ESP.getFreeHeap());
  }

  return true;
}

}  // namespace VA
