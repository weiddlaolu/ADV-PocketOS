#include <M5Unified.h>
#include "config.h"
#include "ui.h"
#include "input.h"
#include "sound.h"
#include "apps.h"
#include <math.h>

namespace AppIChing {

// 八卦（自下而上三位，1=阳）
// 0乾 1兑 2离 3震 4巽 5坎 6艮 7坤
static const char* TRIGRAM[8] = {"乾", "兑", "离", "震", "巽", "坎", "艮", "坤"};
static const uint8_t TRIGRAM_BITS[8] = {0b111, 0b110, 0b101, 0b100, 0b011, 0b010, 0b001, 0b000};

// 64 卦：行=上卦，列=下卦（顺序 乾兑离震巽坎艮坤）
static const char* HEX_NAME[8][8] = {
  {"乾为天", "天泽履", "天火同人", "天雷无妄", "天风姤", "天水讼", "天山遁", "天地否"},
  {"泽天夬", "兑为泽", "泽火革", "泽雷随", "泽风大过", "泽水困", "泽山咸", "泽地萃"},
  {"火天大有", "火泽睽", "离为火", "火雷噬嗑", "火风鼎", "火水未济", "火山旅", "火地晋"},
  {"雷天大壮", "雷泽归妹", "雷火丰", "震为雷", "雷风恒", "雷水解", "雷山小过", "雷地豫"},
  {"风天小畜", "风泽中孚", "风火家人", "风雷益", "巽为风", "风水涣", "风山渐", "风地观"},
  {"水天需", "水泽节", "水火既济", "水雷屯", "水风井", "坎为水", "水山蹇", "水地比"},
  {"山天大畜", "山泽损", "山火贲", "山雷颐", "山风蛊", "山水蒙", "艮为山", "山地剥"},
  {"地天泰", "地泽临", "地火明夷", "地雷复", "地风升", "地水师", "地山谦", "坤为地"},
};

// 一句话解卦（白话，非经典原文）
static const char* HEX_TIP[8][8] = {
  {"刚健自强，宜进取忌硬碰", "谨慎践行，步步为营", "同心协力，利合众", "守正勿妄，顺其自然", "防微杜渐，遇合需慎", "争讼宜止，退让为上", "适时退避，静待时机", "闭塞不通，守拙为宜"},
  {"当断则断，去恶务尽", "以悦待人，朋友讲习", "顺势变革，取信于人", "随时而动，不固执", "负重过甚，需减负", "困中守志，待援", "以诚感人，感而遂通", "聚合人心，宜祭祀"},
  {"光明磊落，顺势而为", "求同存异，小事可为", "依附正道，光明普照", "除梗通阻，明断是非", "鼎新立业，稳中求变", "未成之时，谨慎收尾", "旅居在外，守礼谦和", "上进有得，宜见大人"},
  {"震动奋发，勿轻举妄动", "嫁娶有时，位不正需慎", "盛极之时，防转衰", "雷动惊惧，处变不惊", "持之以恒，守常为吉", "解难脱困，宜速宜柔", "小事可为，不宜大举", "安乐和顺，宜备后患"},
  {"小有积蓄，宜渐进", "诚信感物，中正得人心", "治家有序，先立规矩", "损上益下，见善则迁", "顺风而行，谦逊以进", "涣散宜聚，化解隔阂", "循序渐进，如水浸润", "观照自省，以正示人"},
  {"待时而动，需耐心", "节制有度，不可过", "已成之事，守成防变", "初创艰难，宜结盟", "井养不穷，惠及他人", "险中求稳，守信不移", "遇险宜止，反省己身", "亲比相辅，择善而从"},
  {"厚积待发，养贤蓄力", "减损有余，益于根本", "修饰其表，注重实质", "颐养之道，节制言语", "整饬积弊，革故鼎新", "启蒙受教，虚心求师", "适可而止，安守本位", "剥落衰败，不宜妄动"},
  {"天地交泰，上下同心", "临事以宽，教而后罚", "晦暗中守正，藏锋", "一阳来复，重头再来", "渐进上升，积小成大", "兴师用众，纪律为先", "谦德受益，低调为上", "厚德载物，顺势承载"},
};

// ---------- 状态 ----------
static uint8_t s_lines = 0;          // 已得几爻
static uint8_t s_line[6];            // 1=阳,0=阴
static uint8_t s_moving[6];          // 1=动爻
static bool   s_done = false;
static int    s_page = 0;
static int    s_up = 0, s_low = 0;   // 上卦/下卦索引
static int    s_upB = 0, s_lowB = 0; // 变卦
static bool   s_hasChange = false;

static float s_lastAcc = 0;
static uint32_t s_lastShake = 0;

static void resetCast() {
  s_lines = 0; s_done = false; s_page = 0;
  for (int i = 0; i < 6; i++) { s_line[i] = 0; s_moving[i] = 0; }
  s_hasChange = false;
}

// 用三个"铜钱"起一爻：返回 (阴阳, 是否动)
static void castOneLine(uint8_t& yin_yang, uint8_t& moving) {
  int sum = 0;
  for (int i = 0; i < 3; i++) sum += (esp_random() % 2) ? 3 : 2;  // 3=背(阳面) 2=字
  // 6老阴 7少阳 8少阴 9老阳
  switch (sum) {
    case 6: yin_yang = 0; moving = 1; break;
    case 7: yin_yang = 1; moving = 0; break;
    case 8: yin_yang = 0; moving = 0; break;
    default: yin_yang = 1; moving = 1; break;
  }
}

static void finalize() {
  uint8_t lower = 0, upper = 0;
  for (int i = 0; i < 3; i++) lower |= (s_line[i] << i);
  for (int i = 3; i < 6; i++) upper |= (s_line[i] << (i - 3));
  s_low = 0; s_up = 0;
  for (int i = 0; i < 8; i++) {
    if (TRIGRAM_BITS[i] == lower) s_low = i;
    if (TRIGRAM_BITS[i] == upper) s_up = i;
  }
  // 变卦：动爻取反
  s_hasChange = false;
  uint8_t lowerB = 0, upperB = 0;
  for (int i = 0; i < 3; i++) lowerB |= ((s_line[i] ^ s_moving[i]) << i);
  for (int i = 3; i < 6; i++) upperB |= ((s_line[i] ^ s_moving[i]) << (i - 3));
  if (lowerB != lower || upperB != upper) {
    s_hasChange = true;
    for (int i = 0; i < 8; i++) {
      if (TRIGRAM_BITS[i] == lowerB) s_lowB = i;
      if (TRIGRAM_BITS[i] == upperB) s_upB = i;
    }
  }
  s_done = true;
}

// ---------- 绘制 ----------
static void drawYao(int idx, int x, int y, int w, uint8_t yang, bool moving, bool cur) {
  uint16_t col = moving ? UI::C_RED : (yang ? UI::C_WHITE : UI::C_CYAN);
  if (cur) col = UI::C_YELLOW;
  if (yang) {
    UI::c().fillRect(x, y, w, 6, col);
  } else {
    int half = (w - 8) / 2;
    UI::c().fillRect(x, y, half, 6, col);
    UI::c().fillRect(x + half + 8, y, half, 6, col);
  }
  if (moving) UI::c().drawRect(x - 2, y - 1, w + 4, 8, UI::C_RED);
}

static void drawShake() {
  UI::starfield(millis());
  UI::title("易数  ·  六爻");

  const char* tip = s_lines == 0 ? "摇一摇开始起卦" : (s_lines < 6 ? "再摇一摇，续起下一爻" : "");
  UI::t12(8, 22, tip, UI::C_YELLOW);

  // 六爻：下标 0 = 初爻（画在最下）
  for (int n = 0; n < 6; n++) {
    int y = 40 + n * 15;
    if (n < s_lines) {
      drawYao(n, 14, y, 86, s_line[n], s_moving[n], n == s_lines - 1);
    } else {
      UI::c().drawFastHLine(14, y + 2, 86, UI::C_DGRAY);
    }
  }

  // 六爻标号
  for (int i = 0; i < 6; i++) {
    char b[8];
    snprintf(b, sizeof(b), "%s", (i == 0 ? "初" : i == 5 ? "上" : ""));
    UI::t12(112, 38 + i * 15, b, UI::C_DIM);
  }

  UI::t16(132, 44, "静心", UI::C_WHITE);
  UI::t12(132, 66, "手持机身摇动", UI::C_DIM);
  UI::t12(132, 82, "每次得一爻", UI::C_DIM);
  UI::t12(132, 100, "共六爻成卦", UI::C_DIM);

  UI::statusBar("Opt 返回");
  UI::push();
}

static void drawResult() {
  UI::starfield(millis());
  char b[48];
  snprintf(b, sizeof(b), "易数  ·  %s之%s", TRIGRAM[s_up], TRIGRAM[s_low]);
  UI::title(b);

  // 左：六爻
  for (int i = 0; i < 6; i++) {
    drawYao(i, 10, 24 + (5 - i) * 15, 78, s_line[i], s_moving[i], false);
  }
  UI::t12(96, 24, "本卦", UI::C_DIM);

  // 右：卦名
  UI::t16(120, 26, HEX_NAME[s_up][s_low], UI::C_YELLOW);

  if (s_page == 0) {
    UI::t12(120, 48, HEX_TIP[s_up][s_low], UI::C_WHITE);
  } else {
    if (s_hasChange) {
      snprintf(b, sizeof(b), "变卦：%s", HEX_NAME[s_upB][s_lowB]);
      UI::t12(120, 48, b, UI::C_CYAN);
      UI::t12(120, 66, HEX_TIP[s_upB][s_lowB], UI::C_WHITE);
    } else {
      UI::t12(120, 48, "无动爻，守本卦", UI::C_CYAN);
      UI::t12(120, 66, "静而不变，宜守成", UI::C_WHITE);
    }
  }

  // 动爻数量
  int mv = 0;
  for (int i = 0; i < 6; i++) mv += s_moving[i];
  snprintf(b, sizeof(b), "动爻 %d 个", mv);
  UI::t12(120, 100, b, mv ? UI::C_RED : UI::C_DIM);

  UI::statusBar(s_page == 0 ? "↑↓ 看变卦   Space 重摇" : "↑↓ 回本卦   Space 重摇");
  UI::push();
}

void enter() {
  resetCast();
  s_lastAcc = 0;
  drawShake();
}

bool loop() {
  // 摇动检测
  if (!s_done) {
    float ax, ay, az;
    if (M5.Imu.getAccel(&ax, &ay, &az)) {
      float mag = sqrtf(ax * ax + ay * ay + az * az);
      float delta = fabsf(mag - s_lastAcc);
      s_lastAcc = s_lastAcc * 0.85f + mag * 0.15f;
      if (mag > 1.5f && delta > 0.9f && millis() - s_lastShake > 700) {
        s_lastShake = millis();
        uint8_t yy = 0, mv = 0;
        castOneLine(yy, mv);
        s_line[s_lines] = yy;
        s_moving[s_lines] = mv;
        s_lines++;
        M5.Speaker.tone(880 + s_lines * 60, 60);
        if (s_lines >= 6) { finalize(); Sound::ok(); }
        drawShake();
        if (s_done) drawResult();
      }
    }
  }

  KeyEvt e;
  if (inputPoll(e)) {
    if (e.back) return false;
    if (s_done) {
      if (e.up || e.down) { s_page = 1 - s_page; Sound::key(); drawResult(); }
      if (e.space) { resetCast(); Sound::key(); drawShake(); }
    } else if (e.space) {
      // 键盘也能起一爻，方便没摇动时测试
      uint8_t yy = 0, mv = 0;
      castOneLine(yy, mv);
      s_line[s_lines] = yy; s_moving[s_lines] = mv; s_lines++;
      Sound::key();
      if (s_lines >= 6) { finalize(); drawResult(); } else drawShake();
    }
  }
  return true;
}

}  // namespace AppIChing
