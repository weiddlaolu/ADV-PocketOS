// ============================================================
// app_stock.cpp —— 股票行情 App（列表 + 输入代码实时查询 + 详情）
// 平台：M5Stack Cardputer ADV / ESP32-S3FN8 / 8MB Flash / 无 PSRAM
// 框架：Arduino + PlatformIO (espressif32@6.9.0 / arduino-esp32 2.0.17)
// 依赖：M5Unified、Net::get()、UI::、inputPoll()、Sound::、uiInputText()
//       另加一个 const 表 gbk_gb2312.h（≈7.5KB flash，不占 RAM）
// 接口：namespace AppStock { void enter(); bool loop(); }
// ------------------------------------------------------------
// 数据源：腾讯行情  http://qt.gtimg.cn/q=sh600519,sz000001
//   · 纯 http、免 key、无需 Referer、可批量，6 只约 2.9KB
//   · 返回 GBK，中文名用内置 GB2312 表转 UTF-8
//   · 字段：1名称 2代码 3现价 4昨收 5今开 6成交量 30时间 31涨跌 32涨跌幅 33最高 34最低
// 按键：↑↓选择  Enter详情  Q输入代码  R刷新  Opt返回/退出
// ============================================================
#include <Arduino.h>
#include "apps.h"
#include "ui.h"
#include "net.h"
#include "sound.h"
#include "input.h"
#include "gbk_gb2312.h"

namespace AppStock {

// ---------------- 配置 ----------------
static const uint8_t  MAX_STOCKS     = 8;
static const uint8_t  VISIBLE_ROWS   = 3;   // 字放大，一屏 3 行
static const int      HTTP_TIMEOUT   = 5000;
static const uint32_t AUTO_REFRESH_MS = 60000;

// ---------------- 数据 ----------------
struct Stk {
  char   code[8];
  char   market[4];
  char   name[28];
  double price, prev, open, high, low, chg, pct;
  char   time[8];
  bool   valid;
};

static Stk      s_list[MAX_STOCKS];
static uint8_t  s_count = 0;
static int      s_sel   = 0;
static int      s_top   = 0;
static uint8_t  s_mode  = 0;        // 0=列表 1=详情
static char     s_msg[44] = "";
static uint32_t s_lastFetch = 0;

// ---------------- GBK → UTF-8 ----------------
static uint16_t gbkLookup(uint8_t hi, uint8_t lo) {
  if (hi < 0xB0 || hi > 0xD7) return 0;
  if (lo < 0xA1 || lo > 0xFE) return 0;
  int idx = (hi - 0xB0) * 94 + (lo - 0xA1);
  return pgm_read_word(&g_gbk1[idx]);
}

static void gbkToUtf8(const char* src, char* dst, size_t n) {
  if (!dst || n == 0) return;
  size_t w = 0;
  const uint8_t* p = (const uint8_t*)src;
  while (*p && w + 4 < n) {
    if (*p < 0x80) { dst[w++] = (char)*p++; continue; }
    uint16_t u = gbkLookup(p[0], p[1]);
    if (u == 0) { p += (p[1] ? 2 : 1); continue; }
    if (u < 0x800) {
      dst[w++] = (char)(0xC0 | (u >> 6));
      dst[w++] = (char)(0x80 | (u & 0x3F));
    } else {
      dst[w++] = (char)(0xE0 | (u >> 12));
      dst[w++] = (char)(0x80 | ((u >> 6) & 0x3F));
      dst[w++] = (char)(0x80 | (u & 0x3F));
    }
    p += 2;
  }
  dst[w] = 0;
}

// ---------------- 小工具 ----------------
static String fieldAt(const String& s, int idx) {
  int cur = 0, start = 0;
  int len = (int)s.length();
  for (int i = 0; i <= len; i++) {
    if (i == len || s[i] == '~') {
      if (cur == idx) return s.substring(start, i);
      cur++;
      start = i + 1;
    }
  }
  return String();
}

static bool allDigits(const char* s, int n) {
  for (int i = 0; i < n; i++)
    if (s[i] < '0' || s[i] > '9') return false;
  return true;
}

static bool makeCode(const char* in, char* market, char* code6) {
  if (!in || (int)strlen(in) != 6) return false;
  if (!allDigits(in, 6)) return false;
  memcpy(code6, in, 6);
  code6[6] = 0;

  char c0 = in[0];
  if (c0 == '6' || c0 == '5' || c0 == '9')      strcpy(market, "sh");
  else if (c0 == '0' || c0 == '3' || c0 == '1') strcpy(market, "sz");
  else if (c0 == '4' || c0 == '8')              strcpy(market, "bj");
  else return false;
  return true;
}

static void parseTime(const String& raw, char* out, size_t n) {
  out[0] = 0;
  if (raw.length() < 12) return;
  snprintf(out, n, "%.2s:%.2s", raw.c_str() + 8, raw.c_str() + 10);
}

static void stkCut(const char* src, char* dst, size_t n, int maxChars) {
  if (!dst || n == 0) return;
  size_t w = 0; int c = 0; const uint8_t* p = (const uint8_t*)src;
  while (*p && w + 1 < n) {
    int st = (*p < 0x80) ? 1 : ((*p & 0xE0) == 0xC0) ? 2 : ((*p & 0xF0) == 0xE0) ? 3 : 4;
    if (c >= maxChars) break;
    for (int i = 0; i < st && p[i] && w + 1 < n; i++) dst[w++] = (char)p[i];
    p += st; c++;
  }
  dst[w] = 0;
}

static uint16_t colorOf(double v) {
  if (v > 0.0001)  return UI::C_RED;
  if (v < -0.0001) return UI::C_GREEN;
  return UI::C_DIM;
}

// ---------------- 网络 ----------------
static bool fetchRange(int from, int to) {
  if (from < 0 || to >= (int)s_count || from > to) return false;

  String url = "http://qt.gtimg.cn/q=";
  for (int i = from; i <= to; i++) {
    if (i > from) url += ",";
    url += s_list[i].market;
    url += s_list[i].code;
  }

  String body = Net::get(url.c_str(), HTTP_TIMEOUT);
  if (body.length() == 0) {
    snprintf(s_msg, sizeof(s_msg), "获取失败，按 R 重试");
    return false;
  }

  bool any = false;
  int pos = 0;
  while (pos < (int)body.length()) {
    int k = body.indexOf("v_", pos);
    if (k < 0) break;
    int q1 = body.indexOf('"', k);
    if (q1 < 0) break;
    int q2 = body.indexOf('"', q1 + 1);
    if (q2 < 0) break;

    String symbol  = body.substring(k + 2, q1 - 1);
    String payload = body.substring(q1 + 1, q2);

    int idx = -1;
    for (int i = 0; i < (int)s_count; i++) {
      if (symbol.endsWith(s_list[i].code) &&
          symbol.startsWith(s_list[i].market)) { idx = i; break; }
    }

    if (idx >= 0 && payload.length() > 10) {
      Stk& s = s_list[idx];

      String nm = fieldAt(payload, 1);
      if (nm.length()) gbkToUtf8(nm.c_str(), s.name, sizeof(s.name));

      String sp = fieldAt(payload, 3);
      String sv = fieldAt(payload, 4);
      s.price = sp.length() ? atof(sp.c_str()) : 0;
      s.prev  = sv.length() ? atof(sv.c_str()) : 0;
      String so = fieldAt(payload, 5);
      s.open  = so.length() ? atof(so.c_str()) : 0;
      String sg = fieldAt(payload, 31);
      s.chg   = sg.length() ? atof(sg.c_str()) : 0;
      String sc = fieldAt(payload, 32);
      s.pct   = sc.length() ? atof(sc.c_str()) : 0;
      String sh = fieldAt(payload, 33);
      s.high  = sh.length() ? atof(sh.c_str()) : 0;
      String sl = fieldAt(payload, 34);
      s.low   = sl.length() ? atof(sl.c_str()) : 0;
      parseTime(fieldAt(payload, 30), s.time, sizeof(s.time));

      s.valid = (s.price > 0 || s.prev > 0);
      if (s.valid) any = true;
    }
    pos = q2 + 1;
  }

  if (!any && s_msg[0] == 0) snprintf(s_msg, sizeof(s_msg), "解析失败");
  return any;
}

static bool refreshAll() {
  if (!Net::online()) { snprintf(s_msg, sizeof(s_msg), "网络断开"); return false; }
  if (s_count == 0) return false;
  bool ok = fetchRange(0, s_count - 1);
  s_lastFetch = millis();
  if (ok) snprintf(s_msg, sizeof(s_msg), "已更新 %02d:%02d",
                   (int)((millis() / 60000) % 60), (int)((millis() / 1000) % 60));
  return ok;
}

// ---------------- 绘制 ----------------
static void drawList() {
  UI::starfield(millis());
  UI::title("股票");

  if (s_sel < s_top) s_top = s_sel;
  if (s_sel >= s_top + VISIBLE_ROWS) s_top = s_sel - VISIBLE_ROWS + 1;
  if (s_top < 0) s_top = 0;

  for (int i = 0; i < VISIBLE_ROWS; i++) {
    int idx = s_top + i;
    if (idx >= (int)s_count) break;
    int y = 24 + i * 28;

    if (idx == s_sel) UI::c().fillRoundRect(2, y - 3, 236, 26, 4, 0x1904);

    const Stk& s = s_list[idx];
    char nm[24];
    stkCut(s.name[0] ? s.name : s.code, nm, sizeof(nm), 5);
    UI::t16(4, y, nm, s.valid ? UI::C_WHITE : UI::C_DIM);

    if (s.valid) {
      char px[16], pc[16];
      snprintf(px, sizeof(px), "%.2f", s.price);
      snprintf(pc, sizeof(pc), "%+.2f%%", s.pct);
      UI::t16(138, y, px, colorOf(s.chg));
      UI::t16(190, y, pc, colorOf(s.chg));
    } else {
      UI::t16(196, y, "--", UI::C_DIM);
    }
  }

  if (s_count == 0) UI::t12(8, 44, "按 Q 输入代码添加", UI::C_DIM);

  char sb[96];
  if (s_msg[0]) snprintf(sb, sizeof(sb), "%s   ←输代码  Enter详情  ↑↓选择  R刷新  `返回", s_msg);
  else          snprintf(sb, sizeof(sb), "←输代码  Enter详情  ↑↓选择  R刷新  `返回");
  UI::statusBarScroll(sb, millis());
  UI::push();
}

static void drawDetail() {
  UI::starfield(millis());
  UI::title("行情");

  if (s_sel < 0 || s_sel >= (int)s_count) { s_mode = 0; drawList(); return; }
  const Stk& s = s_list[s_sel];

  char nm[16];
  if (s.name[0]) snprintf(nm, sizeof(nm), "%s", s.name);
  else           snprintf(nm, sizeof(nm), "%s", s.code);
  UI::t16(6, 21, nm, UI::C_WHITE);

  char cd[16];
  snprintf(cd, sizeof(cd), "%s%s", s.market, s.code);
  UI::t12(196, 23, cd, UI::C_DIM);

  if (s.valid) {
    char big[20];
    snprintf(big, sizeof(big), "%.2f", s.price);
    UI::t24(6, 40, big, colorOf(s.chg));

    char chg[32];
    snprintf(chg, sizeof(chg), "%+.2f  %+.2f%%", s.chg, s.pct);
    UI::t16(104, 48, chg, colorOf(s.chg));

    char l1[44], l2[44], l3[32];
    snprintf(l1, sizeof(l1), "今开 %.2f   昨收 %.2f", s.open, s.prev);
    snprintf(l2, sizeof(l2), "最高 %.2f   最低 %.2f", s.high, s.low);
    snprintf(l3, sizeof(l3), "更新 %s", s.time[0] ? s.time : "--");
    UI::t16(4, 74, l1, UI::C_CYAN);
    UI::t16(4, 94, l2, UI::C_CYAN);
    UI::t12(6, 112, l3, UI::C_DIM);
  } else {
    UI::t16(6, 50, "暂无数据", UI::C_DIM);
    UI::t12(6, 76, s_msg, UI::C_RED);
  }

  UI::statusBar("Opt返回  R刷新");
  UI::push();
}

// ---------------- 增删 ----------------
static void addStock(const char* market, const char* code) {
  for (int i = 0; i < (int)s_count; i++) {
    if (!strcmp(s_list[i].code, code) && !strcmp(s_list[i].market, market)) {
      s_sel = i; s_mode = 1; snprintf(s_msg, sizeof(s_msg), "已在列表");
      return;
    }
  }
  if (s_count >= MAX_STOCKS) { snprintf(s_msg, sizeof(s_msg), "最多 %d 只", MAX_STOCKS); return; }

  memset(&s_list[s_count], 0, sizeof(Stk));
  strncpy(s_list[s_count].market, market, 3);
  strncpy(s_list[s_count].code, code, 7);
  s_count++;

  bool ok = fetchRange(s_count - 1, s_count - 1);
  if (ok) {
    s_sel = s_count - 1;
    s_mode = 1;
    snprintf(s_msg, sizeof(s_msg), "已添加");
  } else {
    s_count--;
    snprintf(s_msg, sizeof(s_msg), "未查到该代码");
  }
}

static void loadDefaults() {
  static const char* def[][2] = {
    {"sh", "000001"},
    {"sz", "399001"},
    {"sz", "399006"},
    {"sh", "000300"},
    {"sh", "600519"},
    {"sz", "000001"},
  };
  s_count = 0;
  for (auto& d : def) {
    if (s_count >= MAX_STOCKS) break;
    memset(&s_list[s_count], 0, sizeof(Stk));
    strncpy(s_list[s_count].market, d[0], 3);
    strncpy(s_list[s_count].code, d[1], 7);
    s_count++;
  }
}

// ---------------- 输入代码 ----------------
static void promptCode() {
  String code;
  if (!uiInputText("股票代码", "输入 6 位数字，如 600519", code, 6)) {
    drawList();
    return;
  }
  code.trim();

  char mk[4] = {0}, c6[8] = {0};
  if ((int)code.length() != 6 || !makeCode(code.c_str(), mk, c6)) {
    snprintf(s_msg, sizeof(s_msg), "代码需为 6 位数字");
    Sound::err();
    drawList();
    return;
  }
  code = "";

  UI::starfield(millis());
  UI::title("查询中");
  UI::t16(8, 50, "查询中…", UI::C_DIM);
  UI::push();

  addStock(mk, c6);
  if (s_mode == 1) drawDetail();
  else             drawList();
  if (strstr(s_msg, "已添加") || strstr(s_msg, "已在列表")) Sound::ok();
}

// ---------------- 入口 ----------------
void enter() {
  s_mode = 0;
  s_sel = 0;
  s_top = 0;
  s_msg[0] = 0;

  size_t heap0 = ESP.getFreeHeap();
  loadDefaults();

  // 先出界面再请求
  UI::starfield(millis());
  UI::title("股票");
  UI::t16(8, 50, "加载中…", UI::C_DIM);
  UI::statusBar("请稍候");
  UI::push();

  refreshAll();
  drawList();

  Serial.printf("[AppStock] enter heap %u -> %u\n",
                (unsigned)heap0, (unsigned)ESP.getFreeHeap());
}

bool loop() {
  static uint32_t lastDraw = 0;
  if (millis() - lastDraw > 300) {          // 状态栏滚动
    lastDraw = millis();
    if (s_mode == 1) drawDetail(); else drawList();
  }

  KeyEvt e;
  if (!inputPoll(e)) return true;

  // ---------- 详情 ----------
  if (s_mode == 1) {
    if (e.back) { s_mode = 0; drawList(); Sound::key(); return true; }
    if (e.ch == 'r' || e.ch == 'R' || e.right) {
      UI::t12(6, 120, "刷新中…", UI::C_DIM);
      UI::push();
      refreshAll();
      drawDetail();
      return true;
    }
    if (e.ok) { s_mode = 0; drawList(); Sound::key(); return true; }
    return true;
  }

  // ---------- 列表 ----------
  if (e.back) {
    Serial.printf("[AppStock] exit heap %u\n", (unsigned)ESP.getFreeHeap());
    return false;
  }
  if (e.up) {
    if (s_sel > 0) s_sel--;
    Sound::key(); drawList(); return true;
  }
  if (e.down) {
    if (s_sel < (int)s_count - 1) s_sel++;
    Sound::key(); drawList(); return true;
  }
  if (e.ok) {
    if (s_count > 0) { s_mode = 1; drawDetail(); Sound::ok(); }
    return true;
  }
  if (e.ch == 'q' || e.ch == 'Q' || e.left) {
    Sound::key();
    promptCode();
    return true;
  }
  if (e.ch == 'r' || e.ch == 'R') {
    UI::t12(6, 120, "刷新中…", UI::C_DIM);
    UI::push();
    refreshAll();
    drawList();
    return true;
  }

  if (millis() - s_lastFetch > AUTO_REFRESH_MS && Net::online()) {
    refreshAll();
    drawList();
  }
  return true;
}

}  // namespace AppStock
