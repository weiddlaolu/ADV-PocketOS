// ============================================================
// app_news.cpp —— 新闻 App（新浪滚动要闻，纯 HTTP，免 key）
// 规范：namespace AppNews { void enter(); bool loop(); }
//   · 不建画布、不写 drawPixel，全部走 UI::
//   · 按键走 inputPoll(KeyEvt&)
//   · 网络走 Net::get()（阻塞，只在 enter / 按 R / 左右切频道 时调一次）
//   · 只用 M5Unified + ArduinoJson v7 + 原生 HTTPClient（经 Net）
// 数据源：result.data[i].title / intro / url / ctime / media_name
// ============================================================
#include <Arduino.h>
#include <ArduinoJson.h>
#include "config.h"
#include "ui.h"
#include "input.h"
#include "sound.h"
#include "net.h"
#include <HTTPClient.h>
#include "apps.h"

namespace AppNews {

// ---------------- 配置 ----------------
#define NEWS_MAX_ITEM   5        // num=5，别加大，体积会翻倍
#define NEWS_LINES      3        // 一屏 3 行（字放大）
#define NEWS_TITLE_CH   20       // 标题最多 20 个汉字（显示时还会按像素再裁）

static const char* API_FMT =
    "http://feed.mix.sina.com.cn/api/roll/get?pageid=153&lid=%s&num=5&page=1";

// lid：2510 国内要闻 / 2509 国际
struct FeedDef {
  const char* lid;
  const char* name;
};
static const FeedDef FEEDS[] = {
  { "2510", "国内" },
  { "2509", "国际" },
};
static const int FEED_N = 2;

// ---------------- 数据 ----------------
struct Item {
  String title;
  String intro;
  String url;
  String date;   // "05-27"
  String media;
};

static Item     s_it[NEWS_MAX_ITEM];
static int      s_n      = 0;
static int      s_sel    = 0;
static int      s_cat    = 0;
static bool     s_detail = false;
static bool     s_fail   = false;
static String   s_status = "加载中…";

// ---------------- UTF-8 工具 ----------------
static int u8step(uint8_t c) {
  if (c < 0x80) return 1;
  if ((c & 0xE0) == 0xC0) return 2;
  if ((c & 0xF0) == 0xE0) return 3;
  if ((c & 0xF8) == 0xF0) return 4;
  return 1;
}

// 按字符截断（不会切坏汉字）
static String u8cut(const String& s, int maxCh) {
  if (maxCh <= 0) return String();
  String out;
  int n = 0;
  int i = 0;
  while (i < (int)s.length() && n < maxCh) {
    int st = u8step((uint8_t)s[i]);
    if (i + st > (int)s.length()) break;
    out += s.substring(i, i + st);
    i += st;
    n++;
  }
  return out;
}

// 按像素宽度裁剪，超长补省略号
static String fitText(const String& s, int maxW, int size) {
  if (UI::textW(s.c_str(), size) <= maxW) return s;
  String out;
  int i = 0;
  while (i < (int)s.length()) {
    int st = u8step((uint8_t)s[i]);
    if (i + st > (int)s.length()) break;
    String nx = out + s.substring(i, i + st);
    if (UI::textW((nx + "…").c_str(), size) > maxW) {
      out += "…";
      break;
    }
    out = nx;
    i += st;
  }
  return out;
}

// 按像素宽度折行，返回实际行数
static int wrapLines(const String& s, int maxW, int size, String* out, int maxLines) {
  int line = 0;
  int i = 0;
  while (i < (int)s.length() && line < maxLines) {
    String cur;
    while (i < (int)s.length()) {
      int st = u8step((uint8_t)s[i]);
      if (i + st > (int)s.length()) break;
      String nx = cur + s.substring(i, i + st);
      if (UI::textW(nx.c_str(), size) > maxW && cur.length() > 0) break;
      cur = nx;
      i += st;
    }
    out[line++] = cur;
  }
  return line;
}

// ctime(unix 秒) → "MM-DD"
static String fmtDate(long ts) {
  if (ts <= 0) return String();
  ts += 8 * 3600;                    // 东八区
  long days = ts / 86400;
  long sod  = ts % 86400;
  (void)sod;
  // 1970-01-01 起推算月日
  static const int mdays[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
  int year = 1970;
  while (true) {
    bool leap = (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
    long ydays = leap ? 366 : 365;
    if (days < ydays) break;
    days -= ydays;
    year++;
  }
  bool leap = (year % 4 == 0 && year % 100 != 0) || (year % 400 == 0);
  int mon = 0;
  while (mon < 12) {
    int dm = mdays[mon] + ((mon == 1 && leap) ? 1 : 0);
    if (days < dm) break;
    days -= dm;
    mon++;
  }
  char b[8];
  snprintf(b, sizeof(b), "%02d-%02d", mon + 1, (int)days + 1);
  return String(b);
}

// ---------------- 内存 ----------------
static void clearItems() {
  for (int i = 0; i < NEWS_MAX_ITEM; i++) {
    s_it[i].title = String();
    s_it[i].intro = String();
    s_it[i].url   = String();
    s_it[i].date  = String();
    s_it[i].media = String();
  }
  s_n = 0;
  s_sel = 0;
}

// ---------------- 解析 ----------------
static bool parseDoc(JsonDocument& doc) {
  JsonArray arr = doc["result"]["data"];
  if (arr.isNull()) {
    s_status = "无数据字段";
    return false;
  }
  int n = 0;
  for (JsonObject o : arr) {
    if (n >= NEWS_MAX_ITEM) break;
    const char* t = o["title"] | "";
    if (!t || !t[0]) continue;

    s_it[n].title = u8cut(String(t), NEWS_TITLE_CH);
    s_it[n].intro = String(o["intro"] | "");
    s_it[n].url   = String(o["url"] | "");
    s_it[n].media = String(o["media_name"] | "");

    String cs = o["ctime"].as<String>();
    s_it[n].date = fmtDate(cs.toInt());
    n++;
  }
  s_n = n;

  if (n == 0) {
    s_status = "返回空数据";
    return false;
  }
  s_status = String(FEEDS[s_cat].name) + " · " + (s_it[0].date.length() ? s_it[0].date : String("--"));
  return true;
}

// ---------------- 拉取（流式解析，不把 14KB 整包放进堆） ----------------
static bool fetchNews() {
  if (!Net::online()) {
    s_status = "网络断开";
    s_fail = true;
    return false;
  }

  char url[128];
  snprintf(url, sizeof(url), API_FMT, FEEDS[s_cat].lid);

  HTTPClient http;
  http.setConnectTimeout(5000);
  http.setTimeout(8000);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.useHTTP10(true);            // 关键：避免 chunked，流式解析才拿得到纯 JSON
  http.addHeader("Accept-Encoding", "identity");
  if (!http.begin(url)) {
    s_status = "连接失败";
    s_fail = true;
    return false;
  }
  int code = http.GET();
  Serial.printf("[news] GET %s -> %d len=%d heap=%u\n", url, code, (int)http.getSize(), (unsigned)ESP.getFreeHeap());
  if (code != 200) {
    s_status = String("HTTP ") + code;
    http.end();
    s_fail = true;
    return false;
  }

  JsonDocument filter;
  filter["result"]["data"][0]["title"]      = true;
  filter["result"]["data"][0]["intro"]      = true;
  filter["result"]["data"][0]["url"]        = true;
  filter["result"]["data"][0]["ctime"]      = true;
  filter["result"]["data"][0]["media_name"] = true;

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
  http.end();
  if (err) {
    s_status = String("解析:") + err.c_str();
    Serial.printf("[news] json err=%s\n", err.c_str());
    s_fail = true;
    return false;
  }
  bool ok = parseDoc(doc);
  s_fail = !ok;
  return ok;
}

// ---------------- 绘制 ----------------
static void drawLoading() {
  UI::starfield(millis());
  UI::title("新闻");
  UI::tCenter(58, "加载中…", UI::C_CYAN, 16);
  UI::statusBar(FEEDS[s_cat].name);
  UI::push();
}

static void drawList() {
  UI::starfield(millis());
  UI::title("新闻");

  if (s_n == 0) {
    UI::t16(8, 48, s_fail ? "获取失败" : "暂无数据", UI::C_DIM);
    UI::t12(8, 70, "按 R 重试，← → 切频道", UI::C_DGRAY);
  } else {
    int top = (s_sel >= NEWS_LINES) ? (s_sel - NEWS_LINES + 1) : 0;
    for (int i = 0; i < NEWS_LINES; i++) {
      int idx = top + i;
      if (idx >= s_n) break;
      int y = 26 + i * 28;

      if (idx == s_sel) {
        UI::c().fillRoundRect(3, y - 3, 234, 26, 4, UI::C_NAVY);
      }
      char no[4];
      snprintf(no, sizeof(no), "%d", idx + 1);
      UI::t16(4, y, no, idx == s_sel ? UI::C_YELLOW : UI::C_DGRAY);
      UI::t16(22, y, fitText(s_it[idx].title, 206, 16).c_str(), UI::C_WHITE);
    }
  }

  char sb[80];
  snprintf(sb, sizeof(sb), "%s %d/%d   ↑↓  Enter详情  ←→频道  R刷新  `返回",
           s_status.c_str(), s_n ? (s_sel + 1) : 0, s_n);
  UI::statusBarScroll(sb, millis());
  UI::push();
}

static void drawDetail() {
  UI::starfield(millis());
  UI::title("新闻详情");

  if (s_n == 0 || s_sel < 0 || s_sel >= s_n) {
    s_detail = false;
    return;
  }
  const Item& it = s_it[s_sel];

  UI::t16(4, 20, fitText(it.title, 230, 16).c_str(), UI::C_YELLOW);

  String lines[5];
  int ln = wrapLines(it.intro, 226, 16, lines, 3);
  int y = 44;
  for (int i = 0; i < ln; i++) {
    UI::t16(4, y, lines[i].c_str(), UI::C_WHITE);
    y += 20;
  }

  char tail[48];
  snprintf(tail, sizeof(tail), "%s %s",
           it.media.length() ? it.media.c_str() : "新浪",
           it.date.length() ? it.date.c_str() : "");
  UI::t12(6, 108, tail, UI::C_CYAN);

  UI::statusBar("Enter/Opt 返回");
  UI::push();
}

// ---------------- App 入口 ----------------
void enter() {
  clearItems();
  s_cat = 0;
  s_detail = false;
  s_fail = false;
  s_status = "加载中…";

  Serial.printf("[News] enter free=%u\n", (unsigned)ESP.getFreeHeap());

  drawLoading();     // 先出画面，再请求
  fetchNews();       // 阻塞 ≤5s
  drawList();
}

bool loop() {
  static uint32_t lastDraw = 0;
  if (millis() - lastDraw > 300) {          // 状态栏滚动
    lastDraw = millis();
    if (s_detail) drawDetail(); else drawList();
  }

  KeyEvt e;
  if (!inputPoll(e)) return true;

  // 退出 / 返回
  if (e.back) {
    if (s_detail) {
      s_detail = false;
      drawList();
      return true;
    }
    clearItems();
    Serial.printf("[News] exit free=%u\n", (unsigned)ESP.getFreeHeap());
    return false;
  }

  // 详情页
  if (s_detail) {
    if (e.ok || e.up || e.down) {
      s_detail = false;
      drawList();
    }
    return true;
  }

  if (e.up && s_sel > 0) {
    s_sel--;
    Sound::key();
    drawList();
    return true;
  }
  if (e.down && s_sel < s_n - 1) {
    s_sel++;
    Sound::key();
    drawList();
    return true;
  }
  if (e.ok && s_n > 0) {
    s_detail = true;
    Sound::key();
    drawDetail();
    return true;
  }

  // 切频道
  if (e.left || e.right) {
    s_cat = (s_cat + (e.right ? 1 : FEED_N - 1)) % FEED_N;
    clearItems();
    s_detail = false;
    s_status = "加载中…";
    Sound::key();
    drawLoading();
    fetchNews();
    drawList();
    return true;
  }

  // 手动刷新
  if (e.ch == 'r' || e.ch == 'R') {
    s_status = "加载中…";
    Sound::key();
    drawLoading();
    fetchNews();
    drawList();
    return true;
  }

  return true;
}

}  // namespace AppNews
