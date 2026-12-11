#include <M5Unified.h>
#include <SD.h>
#include <driver/rmt.h>
#include "config.h"
#include "ui.h"
#include "input.h"
#include "sound.h"
#include "apps.h"

// ============================================================
// 遥控器：直接读 Flipper-IRDB 的 .ir 文件（type: raw）
// SD 目录： /ir/ac/<品牌>/*.ir   /ir/tv/<品牌>/*.ir
// 码库来源：https://github.com/Lucaslhm/Flipper-IRDB
// ============================================================

namespace AppIr {

static bool s_rmtReady = false;
static const uint32_t TICKS_PER_US = 10;   // clk_div=8 → 10MHz → 0.1us/tick

static void rmtInit() {
  if (s_rmtReady) return;
  rmt_config_t cfg = RMT_DEFAULT_CONFIG_TX((gpio_num_t)PIN_IR_TX, RMT_CHANNEL_0);
  cfg.clk_div = 8;
  rmt_config(&cfg);
  rmt_driver_install(cfg.channel, 0, 0);
  rmt_set_tx_carrier(RMT_CHANNEL_0, true, false, 38000, RMT_CARRIER_LEVEL_HIGH);
  s_rmtReady = true;
  pinMode(PIN_IR_TX, OUTPUT);
}

static bool sendDurations(const uint16_t* d, int n) {
  if (n < 2) return false;
  rmtInit();
  const int MAXIT = 520;
  static rmt_item32_t items[MAXIT];
  int cnt = 0;
  for (int i = 0; i < n && cnt < MAXIT; i++) {
    uint32_t ticks = (uint32_t)d[i] * TICKS_PER_US;
    if (ticks > 32000) ticks = 32000;
    uint8_t lvl = (i % 2 == 0) ? 1 : 0;
    if (cnt == 0) {
      items[0].level0 = lvl; items[0].duration0 = ticks;
      items[0].level1 = 0;   items[0].duration1 = 0;
      cnt = 1;
    } else {
      rmt_item32_t* last = &items[cnt - 1];
      if (last->duration1 == 0) { last->level1 = lvl; last->duration1 = ticks; }
      else {
        items[cnt].level0 = lvl; items[cnt].duration0 = ticks;
        items[cnt].level1 = 0;   items[cnt].duration1 = 0;
        cnt++;
      }
    }
  }
  return rmt_write_items(RMT_CHANNEL_0, items, cnt, true) == ESP_OK;
}

// ---------- 品牌表 ----------
static const char* CAT_NAME[2] = {"空调", "电视"};
static const char* CAT_DIR[2]  = {"/ir/ac", "/ir/tv"};

struct Brand { const char* cn; const char* dir; };
static const Brand AC_BRAND[] = {
  {"格力", "GREE"}, {"美的", "Midea"}, {"海尔", "Haier"},
  {"海信", "Hisense"}, {"TCL", "TCL"}, {"志高", "Chigo"}, {"科龙", "Kelon"}
};
static const Brand TV_BRAND[] = {
  {"小米", "Xiaomi"}, {"海信", "Hisense"}, {"TCL", "TCL"},
  {"海尔", "Haier"}, {"索尼", "Sony"}, {"三星", "Samsung"}, {"LG", "LG"}
};
static const int AC_N = sizeof(AC_BRAND) / sizeof(AC_BRAND[0]);
static const int TV_N = sizeof(TV_BRAND) / sizeof(TV_BRAND[0]);

static int s_cat = 0, s_brand = 0, s_file = 0, s_key = 0;
static int s_level = 0;      // 0 类别 1 品牌 2 遥控器 3 按键
static String s_msg;

static const Brand* brands() { return (s_cat == 0) ? AC_BRAND : TV_BRAND; }
static int brandCount()      { return (s_cat == 0) ? AC_N : TV_N; }

// ---------- 文件列表 ----------
static String s_files[64];
static int    s_fileN = 0;

static void scanFiles() {
  s_fileN = 0;
  if (!sdReady()) return;
  String dir = String(CAT_DIR[s_cat]) + "/" + brands()[s_brand].dir;
  File d = SD.open(dir.c_str());
  if (!d || !d.isDirectory()) return;
  File f;
  while (s_fileN < 64 && (f = d.openNextFile())) {
    String n = String(f.name());
    int slash = n.lastIndexOf('/');
    if (slash >= 0) n = n.substring(slash + 1);
    if (!f.isDirectory() && (n.endsWith(".ir") || n.endsWith(".IR"))) s_files[s_fileN++] = n;
    f.close();
  }
  d.close();
  for (int i = 0; i < s_fileN; i++)
    for (int j = i + 1; j < s_fileN; j++)
      if (s_files[j] < s_files[i]) { String t = s_files[i]; s_files[i] = s_files[j]; s_files[j] = t; }
}

static String curPath() {
  return String(CAT_DIR[s_cat]) + "/" + brands()[s_brand].dir + "/" + s_files[s_file];
}

// ---------- .ir 解析 ----------
struct Entry { String name; size_t off; };
static Entry s_ent[40];
static int   s_entN = 0;

static void parseNames() {
  s_entN = 0;
  if (!sdReady()) return;
  File f = SD.open(curPath().c_str(), FILE_READ);
  if (!f) return;
  String pending;
  while (f.available() && s_entN < 40) {
    size_t pos = f.position();
    String line = f.readStringUntil('\n');
    line.trim();
    if (line.startsWith("name:")) { pending = line.substring(5); pending.trim(); }
    else if (line.startsWith("data:")) {
      s_ent[s_entN].name = pending.length() ? pending : String("未命名");
      s_ent[s_entN].off = pos;
      s_entN++; pending = "";
    }
  }
  f.close();
}

static int readDataAt(size_t off, uint16_t* out, int maxN) {
  File f = SD.open(curPath().c_str(), FILE_READ);
  if (!f) return 0;
  f.seek(off);
  String line = f.readStringUntil('\n');
  f.close();
  if (!line.startsWith("data:")) return 0;
  int n = 0;
  const char* p = line.c_str() + 5;
  while (*p && n < maxN) {
    while (*p == ' ' || *p == '\t' || *p == '\r') p++;
    if (!*p) break;
    long v = strtol(p, (char**)&p, 10);
    if (v <= 0) continue;
    if (v > 65535) v = 65535;
    out[n++] = (uint16_t)v;
  }
  return n;
}

// ---------- 绘制 ----------
static void drawList(const char* head, String* items, int cnt, int sel, const char* hint) {
  UI::starfield(millis());
  UI::title(head);
  if (cnt == 0) {
    UI::tCenter(50, "没有找到 .ir 码库文件", UI::C_RED, 16);
    UI::tCenter(72, "把码库拷到 SD 卡 /ir 目录", UI::C_DIM, 12);
  } else {
    int top = (sel > 3) ? sel - 3 : 0;
    for (int i = 0; i < 4 && top + i < cnt; i++) {
      int idx = top + i, y = 24 + i * 18;
      if (idx == sel) UI::c().fillRect(2, y - 3, 236, 18, UI::C_TEAL);
      UI::t16(10, y, items[idx].c_str(), idx == sel ? UI::C_YELLOW : UI::C_WHITE);
    }
  }
  UI::statusBar(s_msg.length() ? s_msg.c_str() : hint);
  UI::push();
}

static void drawBrand() {
  String items[8];
  int n = brandCount();
  for (int i = 0; i < n; i++) items[i] = brands()[i].cn;
  drawList((s_cat == 0) ? "遥控器 · 空调" : "遥控器 · 电视", items, n, s_brand,
           "↑↓ 选品牌  Enter 进入  Opt 返回");
}

static void drawFiles() {
  drawList(brands()[s_brand].cn, s_files, s_fileN, s_file,
           "↑↓ 选遥控器  Enter 进入  Opt 返回");
}

static void drawKeys() {
  char head[40];
  snprintf(head, sizeof(head), "%s · 按键", brands()[s_brand].cn);
  UI::starfield(millis());
  UI::title(head);
  int top = (s_key > 3) ? s_key - 3 : 0;
  for (int i = 0; i < 4 && top + i < s_entN; i++) {
    int idx = top + i, y = 24 + i * 18;
    if (idx == s_key) UI::c().fillRect(2, y - 3, 236, 18, UI::C_TEAL);
    UI::t16(10, y, s_ent[idx].name.c_str(), idx == s_key ? UI::C_YELLOW : UI::C_WHITE);
  }
  UI::statusBar(s_msg.length() ? s_msg.c_str() : "↑↓ 换键  Enter 发射  Opt 返回");
  UI::push();
}

// ---------- 流程 ----------
void enter() {
  s_level = 0; s_cat = 0; s_brand = 0; s_file = 0; s_key = 0; s_msg = "";
  drawBrand();
}

bool loop() {
  KeyEvt e;
  if (!inputPoll(e)) return true;

  if (e.back) {
    if (s_level == 0) return false;
    s_level--; s_msg = "";
    if (s_level == 2) { scanFiles(); drawFiles(); }
    else drawBrand();
    return true;
  }

  if (s_level == 0) {
    if (e.up || e.down) { s_cat = 1 - s_cat; s_brand = 0; Sound::key(); drawBrand(); }
    else if (e.ok) { s_level = 1; s_brand = 0; s_msg = ""; Sound::ok(); drawBrand(); }
  } else if (s_level == 1) {
    int n = brandCount();
    if (n <= 0) { s_msg = "没有品牌（SD 未挂载？）"; Sound::err(); drawBrand(); return true; }
    if (e.up)        { s_brand = (s_brand + n - 1) % n; Sound::key(); drawBrand(); }
    else if (e.down) { s_brand = (s_brand + 1) % n; Sound::key(); drawBrand(); }
    else if (e.ok) {
      scanFiles();
      if (s_fileN == 0) { s_msg = "这个品牌没有码库"; Sound::err(); drawFiles(); return true; }
      s_file = 0; s_level = 2; s_msg = ""; Sound::ok(); drawFiles();
    }
  } else if (s_level == 2) {
    if (s_fileN <= 0) { s_msg = "没有码库文件"; Sound::err(); drawFiles(); return true; }
    if (e.up)        { s_file = (s_file + s_fileN - 1) % s_fileN; Sound::key(); drawFiles(); }
    else if (e.down) { s_file = (s_file + 1) % s_fileN; Sound::key(); drawFiles(); }
    else if (e.ok) {
      parseNames();
      if (s_entN == 0) { s_msg = "文件里没有可发信号"; Sound::err(); drawFiles(); return true; }
      s_key = 0; s_level = 3; s_msg = ""; Sound::ok(); drawKeys();
    }
  } else {
    if (s_entN <= 0) { s_msg = "没有可发按键"; Sound::err(); drawKeys(); return true; }
    if (e.up)        { s_key = (s_key + s_entN - 1) % s_entN; Sound::key(); drawKeys(); }
    else if (e.down) { s_key = (s_key + 1) % s_entN; Sound::key(); drawKeys(); }
    else if (e.ok) {
      static uint16_t buf[620];
      int n = readDataAt(s_ent[s_key].off, buf, 620);
      if (n < 2) { s_msg = "数据解析失败"; Sound::err(); drawKeys(); return true; }
      sendDurations(buf, n);
      s_msg = "已发射";
      Sound::ok();
      drawKeys();
    }
  }
  return true;
}

}  // namespace AppIr
