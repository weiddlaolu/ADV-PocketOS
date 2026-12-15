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

// ---------------- 状态 ----------------
static Preferences s_pref;
static bool    s_prefOk  = false;
static bool    s_inited = false;
static bool    s_busy   = false;
static bool    s_ctrlPrev = false;

static int8_t  s_cur[KWS::TPL_BYTES];
static int8_t  s_ref[KWS::TPL_BYTES];

static int     s_target = -1;
static int     s_hitIdx = -1;        // recognize() 命中的命令下标
static int     s_thresh = 60;        // DTW 归一化距离阈值（×10 尺度），越小越严
static char    s_lastMsg[56] = "";

// ---------------- NVS ----------------
static void keyOf(int i, char* out, size_t n) { snprintf(out, n, "c%d", i); }

static bool hasTpl(int i) {
  if (!s_prefOk) return false;
  char k[8]; keyOf(i, k, sizeof(k));
  return s_pref.getBytesLength(k) == KWS::TPL_BYTES;
}

static bool loadTpl(int i, int8_t* buf) {
  if (!s_prefOk) return false;
  char k[8]; keyOf(i, k, sizeof(k));
  return s_pref.getBytes(k, buf, KWS::TPL_BYTES) == KWS::TPL_BYTES;
}

static bool saveTpl(int i, const int8_t* buf) {
  if (!s_prefOk) return false;
  char k[8]; keyOf(i, k, sizeof(k));
  return s_pref.putBytes(k, buf, KWS::TPL_BYTES) == KWS::TPL_BYTES;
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
  hint2("● 录音中", CMDS[i].word, UI::C_RED);

  int n = KWS::recordAndExtract(s_cur);
  if (n <= 0) {
    hint2("录音失败", "检查麦克风", UI::C_RED);
    Sound::err();
    delay(800);
    return false;
  }

  hint2("处理中", nullptr, UI::C_DIM);
  if (!saveTpl(i, s_cur)) {
    hint2("保存失败", "NVS 空间不足", UI::C_RED);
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

  int idx = 0;
  for (int i = 0; i < NCMD; i++) {
    if (hasTpl(i)) continue;
    learnOne(i, idx, total);
    idx++;
    if (idx < total) delay(250);
  }

  hint2("学习完成", "按 Ctrl 试一下", UI::C_GREEN);
  Sound::ok();
  delay(1200);
}

// ---------------- 识别 ----------------
static bool recognize() {
  hint2("聆听中", "请说命令", UI::C_CYAN);
  delay(200);

  int n = KWS::recordAndExtract(s_cur);
  if (n <= 0) {
    hint2("录音失败", nullptr, UI::C_RED);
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
  snprintf(s_lastMsg, sizeof(s_lastMsg), "%s d=%d", CMDS[bi].word, best);
  s_hitIdx = bi;
  Sound::ok();
  delay(400);
  return true;
}

// ---------------- 对外 ----------------
bool init() {
  if (s_inited) return true;
  s_prefOk = s_pref.begin("vcmd", false);
  bool ok = KWS::begin();
  s_inited = ok;
  Serial.printf("[VA] init kws=%d nvs=%d tpl=%d heap=%u\n",
                (int)ok, (int)s_prefOk, tplCount(), (unsigned)ESP.getFreeHeap());
  return ok;
}

bool busy() { return s_busy; }
int  target() { return s_target; }

bool tick() {
  bool ctrl = M5Cardputer.Keyboard.keysState().ctrl;

  // 只在上升沿触发一次
  if (!ctrl) { s_ctrlPrev = false; return false; }
  if (s_ctrlPrev) return false;
  s_ctrlPrev = true;

  if (!s_inited) return false;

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

  // 第一次：没有模板就走引导学习
  if (tplCount() == 0) {
    guideLearn();
    s_busy = false;
    return true;             // 学完回菜单，不跳转
  }

  bool hit = recognize();
  s_busy = false;

  if (hit && s_hitIdx >= 0 && s_hitIdx < NCMD) {
    s_target = CMDS[s_hitIdx].appIdx;
    Serial.printf("[VA] hit %s -> app %d heap=%u\n",
                  CMDS[s_hitIdx].word, s_target, (unsigned)ESP.getFreeHeap());
  }

  return true;
}

}  // namespace VA
