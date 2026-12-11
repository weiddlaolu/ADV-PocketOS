#include <M5Unified.h>
#include <ArduinoJson.h>
#include "config.h"
#include "ui.h"
#include "input.h"
#include "sound.h"
#include "net.h"
#include "apps.h"

namespace AppWeather {

struct City { const char* name; float lat; float lon; };
static const City CITIES[5] = {
  {"西安", 34.34f, 108.94f},
  {"上海", 31.23f, 121.47f},
  {"北京", 39.90f, 116.41f},
  {"广州", 23.13f, 113.26f},
  {"渭南", 34.50f, 109.51f}
};

static int  s_city = 0;
static bool s_sel = true;     // true=选城市界面
static bool s_loading = false;
static String s_err;

struct Day { String date; int code; float tmax, tmin; };
static Day s_days[3];
static int s_dayN = 0;

// WMO weather code -> 中文
static const char* wmoText(int c) {
  if (c == 0) return "晴";
  if (c <= 2) return "多云";
  if (c == 3) return "阴";
  if (c >= 45 && c <= 48) return "雾";
  if (c >= 51 && c <= 57) return "毛毛雨";
  if (c >= 61 && c <= 67) return "雨";
  if (c >= 71 && c <= 77) return "雪";
  if (c >= 80 && c <= 82) return "阵雨";
  if (c == 85 || c == 86) return "阵雪";
  if (c >= 95) return "雷阵雨";
  return "未知";
}

static void drawIconSmall(int cx, int cy, int code) {
  if (code == 0 || code == 1) {
    UI::c().fillCircle(cx, cy, 6, UI::C_YELLOW);
  } else if (code <= 3) {
    UI::c().fillCircle(cx - 4, cy - 2, 5, UI::C_YELLOW);
    UI::c().fillCircle(cx + 2, cy + 1, 6, UI::C_WHITE);
    UI::c().fillCircle(cx + 7, cy + 1, 5, UI::C_WHITE);
  } else if (code >= 61 && code <= 82) {
    UI::c().fillCircle(cx - 3, cy - 2, 5, UI::C_GRAY);
    UI::c().fillCircle(cx + 6, cy - 1, 5, UI::C_GRAY);
    for (int i = 0; i < 3; i++)
      UI::c().drawLine(cx - 4 + i * 4, cy + 5, cx - 6 + i * 4, cy + 9, UI::C_CYAN);
  } else if (code >= 71 && code <= 86) {
    for (int i = 0; i < 3; i++) {
      UI::c().drawLine(cx - 6 + i * 4, cy - 2, cx - 2 + i * 4, cy + 2, UI::C_WHITE);
      UI::c().drawLine(cx - 2 + i * 4, cy - 2, cx - 6 + i * 4, cy + 2, UI::C_WHITE);
    }
  } else {
    UI::c().fillCircle(cx, cy, 6, UI::C_GRAY);
  }
}

static bool fetch() {
  const City& ci = CITIES[s_city];
  char url[260];
  snprintf(url, sizeof(url),
    "http://" WEATHER_HOST "/v1/forecast?latitude=%.2f&longitude=%.2f"
    "&daily=weather_code,temperature_2m_max,temperature_2m_min"
    "&timezone=Asia%%2FShanghai&forecast_days=3",
    ci.lat, ci.lon);
  String body = Net::get(url);
  if (!body.length()) { s_err = "网络请求失败"; return false; }

  JsonDocument doc;
  if (deserializeJson(doc, body)) { s_err = "数据解析失败"; return false; }

  JsonArray t  = doc["daily"]["time"];
  JsonArray c  = doc["daily"]["weather_code"];
  JsonArray mx = doc["daily"]["temperature_2m_max"];
  JsonArray mn = doc["daily"]["temperature_2m_min"];
  s_dayN = 0;
  for (int i = 0; i < 3 && i < (int)t.size(); i++) {
    s_days[i].date = String((const char*)t[i]);
    s_days[i].code = c[i] | 0;
    s_days[i].tmax = mx[i] | 0.0f;
    s_days[i].tmin = mn[i] | 0.0f;
    s_dayN++;
  }
  return s_dayN > 0;
}

static void drawCityList() {
  UI::starfield(millis());
  UI::title("天气  ·  选城市");
  for (int i = 0; i < 5; i++) {
    int y = 24 + i * 20;
    bool cur = (i == s_city);
    if (cur) UI::c().fillRect(2, y - 2, 236, 18, UI::C_TEAL);
    UI::t16(12, y, CITIES[i].name, cur ? UI::C_YELLOW : UI::C_WHITE);
  }
  UI::statusBar("↑↓ 选择   Enter 查询");
  UI::push();
}

static void drawForecast() {
  UI::starfield(millis());
  char b[32];
  snprintf(b, sizeof(b), "天气  ·  %s 三天", CITIES[s_city].name);
  UI::title(b);

  if (s_loading) {
    UI::tCenter(56, "正在获取…", UI::C_YELLOW, 16);
    UI::push();
    return;
  }
  if (s_err.length()) {
    UI::tCenter(52, s_err.c_str(), UI::C_RED, 16);
    UI::tCenter(74, "Enter 重试   Opt 返回", UI::C_DIM, 12);
    UI::push();
    return;
  }

  for (int i = 0; i < s_dayN; i++) {
    int x = 4 + i * 78;
    UI::c().drawRect(x, 22, 74, 96, UI::C_DGRAY);
    // 日期（月-日）
    String d = s_days[i].date;
    if (d.length() >= 10) d = d.substring(5);
    UI::t12(x + 6, 26, d.c_str(), UI::C_CYAN);
    drawIconSmall(x + 37, 54, s_days[i].code);
    UI::t12(x + 4, 70, wmoText(s_days[i].code), UI::C_WHITE);
    snprintf(b, sizeof(b), "%.0f°", s_days[i].tmax);
    UI::t16(x + 6, 86, b, UI::C_YELLOW);
    snprintf(b, sizeof(b), "%.0f°", s_days[i].tmin);
    UI::t12(x + 44, 90, b, UI::C_DIM);
  }
  UI::statusBar("Enter 刷新   Opt 换城市");
  UI::push();
}

void enter() {
  s_sel = true;
  s_err = "";
  if (!Net::online()) {
    // 直接给提示，仍允许进入
  }
  drawCityList();
}

bool loop() {
  KeyEvt e;
  if (!inputPoll(e)) {
    if (!s_sel && s_loading) { /* 等待 */ }
    return true;
  }

  if (s_sel) {
    if (e.back) return false;
    if (e.up)   { s_city = (s_city + 4) % 5; Sound::key(); drawCityList(); }
    if (e.down) { s_city = (s_city + 1) % 5; Sound::key(); drawCityList(); }
    if (e.ok) {
      s_sel = false;
      s_err = "";
      if (!Net::online()) {
        s_err = "请先连接 WiFi";
        drawForecast();
      } else {
        s_loading = true; drawForecast();
        if (fetch()) { Sound::ok(); s_err = ""; }
        else Sound::err();
        s_loading = false;
        drawForecast();
      }
    }
  } else {
    if (e.back) { s_sel = true; drawCityList(); return true; }
    if (e.ok) {
      s_loading = true; s_err = ""; drawForecast();
      if (fetch()) { Sound::ok(); } else Sound::err();
      s_loading = false;
      drawForecast();
    }
  }
  return true;
}

}  // namespace AppWeather
