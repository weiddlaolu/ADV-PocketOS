#include <M5Unified.h>
#include "config.h"
#include "ui.h"
#include "input.h"
#include "sound.h"
#include "net.h"
#include "apps.h"
#include "data_lunar.h"
#include <time.h>

namespace AppTime {

// ---------- 公历转天数（Howard Hinnant 算法）----------
static int32_t daysFromCivil(int y, int m, int d) {
  y -= m <= 2;
  const int32_t era = (y >= 0 ? y : y - 399) / 400;
  const uint32_t yoe = (uint32_t)(y - era * 400);
  const uint32_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const uint32_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + (int32_t)doe - 719468;
}

static uint8_t lunarLeapMonth(uint16_t y) { return LUNAR_INFO[y - 1900] & 0xf; }
static uint8_t lunarLeapDays(uint16_t y) {
  return (LUNAR_INFO[y - 1900] & 0x10000) ? 30 : 29;
}
static uint8_t lunarMonthDays(uint16_t y, uint8_t m) {
  return (LUNAR_INFO[y - 1900] & (1u << (16 - m))) ? 30 : 29;
}
static uint16_t lunarYearDays(uint16_t y) {
  uint16_t s = 0;
  for (uint8_t m = 1; m <= 12; m++) s += lunarMonthDays(y, m);
  uint8_t lm = lunarLeapMonth(y);
  if (lm) s += lunarLeapDays(y);
  return s;
}

// 公历 -> 农历
static bool solarToLunar(int sy, int sm, int sd,
                         int* ly, int* lm, int* ld, bool* isLeap) {
  int32_t off = daysFromCivil(sy, sm, sd) - daysFromCivil(1900, 1, 31);
  if (off < 0) return false;
  int y = 1900;
  while (y < 2099 && off >= (int32_t)lunarYearDays(y)) {
    off -= lunarYearDays(y);
    y++;
  }
  uint8_t leap = lunarLeapMonth(y);
  for (uint8_t m = 1; m <= 12; m++) {
    uint8_t d1 = lunarMonthDays(y, m);
    if (off < (int32_t)d1) {
      *ly = y; *lm = m; *ld = off + 1; *isLeap = false;
      return true;
    }
    off -= d1;
    if (leap == m) {
      uint8_t d2 = lunarLeapDays(y);
      if (off < (int32_t)d2) {
        *ly = y; *lm = m; *ld = off + 1; *isLeap = true;
        return true;
      }
      off -= d2;
    }
  }
  return false;
}

static const char* WEEK_CN[7] = {"星期日", "星期一", "星期二", "星期三", "星期四", "星期五", "星期六"};

static struct tm s_tm;
static bool s_timeOK = false;

static bool readTime(struct tm* t) {
  if (!getLocalTime(t, 0)) return false;
  return t->tm_year > 120;  // 2020 之后
}

void enter() {
  bool ok = readTime(&s_tm);
  s_timeOK = ok;
  if ((!ok || s_tm.tm_year < 124) && Net::online()) {
    if (Net::syncTime()) { s_timeOK = readTime(&s_tm); }
  }
}

static void draw() {
  UI::starfield(millis());
  UI::title("时间");

  if (!s_timeOK) {
    UI::tCenter(52, "尚未对时", UI::C_YELLOW, 24);
    UI::tCenter(84, "请先到【网络】连 WiFi", UI::C_DIM, 12);
    UI::statusBar("Opt 返回");
    UI::push();
    return;
  }

  char buf[48];
  int sec = s_tm.tm_sec;

  // 大时间
  snprintf(buf, sizeof(buf), "%02d:%02d", s_tm.tm_hour, s_tm.tm_min);
  UI::t24(28, 22, buf, UI::C_WHITE);
  snprintf(buf, sizeof(buf), ":%02d", sec);
  UI::t16(122, 30, buf, UI::C_CYAN);

  // 星期 + 秒进度
  UI::t16(28, 56, WEEK_CN[s_tm.tm_wday], UI::C_YELLOW);

  int y = s_tm.tm_year + 1900, mo = s_tm.tm_mon + 1, d = s_tm.tm_mday;

  // 公历
  snprintf(buf, sizeof(buf), "%d-%02d-%02d", y, mo, d);
  UI::t12(150, 60, buf, UI::C_DIM);

  // 农历
  int ly = 0, lm = 0, ld = 0;
  bool leap = false;
  if (solarToLunar(y, mo, d, &ly, &lm, &ld, &leap)) {
    const char* gan = GAN_CN[(ly - 1900 + 6) % 10];
    const char* zhi = ZHI_CN[(ly - 1900) % 12];
    const char* zod = ZODIAC_CN[(ly - 1900) % 12];
    snprintf(buf, sizeof(buf), "农历 %s%s年 %s%s %s", gan, zhi,
             leap ? "闰" : "", LUNAR_MONTH_CN[lm - 1], LUNAR_DAY_CN[ld]);
    UI::t12(16, 78, buf, UI::C_WHITE);
    snprintf(buf, sizeof(buf), "生肖%s   %s", zod, leap ? "(闰月)" : "");
    UI::t12(16, 96, buf, UI::C_DIM);
  } else {
    UI::t12(16, 78, "农历换算超出范围", UI::C_RED);
  }

  // 秒进度条
  UI::c().drawRect(16, 112, 208, 4, UI::C_DGRAY);
  UI::c().fillRect(17, 113, (int)(206 * sec / 59), 2, UI::C_CYAN);

  UI::statusBar(Net::online() ? "已联网" : "离线");
  UI::push();
}

bool loop() {
  static uint32_t last = 0;
  if (millis() - last > 200) {
    last = millis();
    if (readTime(&s_tm)) s_timeOK = true;
    draw();
  }
  KeyEvt e;
  if (inputPoll(e)) {
    if (e.back || e.ok) return false;
  }
  return true;
}

}  // namespace AppTime
