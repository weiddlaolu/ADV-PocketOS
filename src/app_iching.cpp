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
// 位序：bit0=初爻（最下），bit2=上爻。兑=011 巽=110 震=001 艮=100
static const char* TRIGRAM[8] = {"乾", "兑", "离", "震", "巽", "坎", "艮", "坤"};
static const uint8_t TRIGRAM_BITS[8] = {0b111, 0b011, 0b101, 0b001, 0b110, 0b010, 0b100, 0b000};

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

// 卦辞（《周易》原文）
static const char* HEX_GUA[8][8] = {
  {"元亨利贞。", "履虎尾，不咥人，亨。", "同人于野，亨。利涉大川，利君子贞。", "元亨利贞。其匪正有眚，不利有攸往。", "女壮，勿用取女。", "有孚窒惕，中吉，终凶。利见大人，不利涉大川。", "亨，小利贞。", "否之匪人，不利君子贞，大往小来。"},
  {"扬于王庭，孚号有厉。告自邑，不利即戎，利有攸往。", "亨，利贞。", "己日乃孚。元亨利贞，悔亡。", "元亨利贞，无咎。", "栋桡，利有攸往，亨。", "亨，贞，大人吉，无咎。有言不信。", "亨，利贞，取女吉。", "亨。王假有庙，利见大人，亨，利贞。用大牲吉，利有攸往。"},
  {"元亨。", "小事吉。", "利贞，亨。畜牝牛吉。", "亨。利用狱。", "元吉，亨。", "亨。小狐汔济，濡其尾，无攸利。", "小亨。旅贞吉。", "康侯用锡马蕃庶，昼日三接。"},
  {"利贞。", "征凶，无攸利。", "亨。王假之，勿忧，宜日中。", "亨。震来虩虩，笑言哑哑。震惊百里，不丧匕鬯。", "亨，无咎，利贞，利有攸往。", "利西南。无所往，其来复吉。有攸往，夙吉。", "亨，利贞。可小事，不可大事。飞鸟遗之音，不宜上宜下，大吉。", "利建侯行师。"},
  {"亨。密云不雨，自我西郊。", "豚鱼吉，利涉大川，利贞。", "利女贞。", "利有攸往，利涉大川。", "小亨，利有攸往，利见大人。", "亨。王假有庙，利涉大川，利贞。", "女归吉，利贞。", "盥而不荐，有孚颙若。"},
  {"有孚，光亨，贞吉。利涉大川。", "亨。苦节不可贞。", "亨小，利贞。初吉终乱。", "元亨，利贞。勿用有攸往，利建侯。", "改邑不改井，无丧无得，往来井井。汔至亦未繘井，羸其瓶，凶。", "习坎，有孚，维心亨，行有尚。", "利西南，不利东北。利见大人，贞吉。", "吉。原筮元永贞，无咎。不宁方来，后夫凶。"},
  {"利贞。不家食吉，利涉大川。", "有孚，元吉，无咎，可贞，利有攸往。曷之用？二簋可用享。", "亨。小利有攸往。", "贞吉。观颐，自求口实。", "元亨，利涉大川。先甲三日，后甲三日。", "亨。匪我求童蒙，童蒙求我。初筮告，再三渎，渎则不告。利贞。", "艮其背，不获其身；行其庭，不见其人。无咎。", "不利有攸往。"},
  {"小往大来，吉亨。", "元亨利贞。至于八月有凶。", "利艰贞。", "亨。出入无疾，朋来无咎。反复其道，七日来复。利有攸往。", "元亨。用见大人，勿恤。南征吉。", "贞，丈人吉，无咎。", "亨，君子有终。", "元亨，利牝马之贞。君子有攸往，先迷后得主，利。西南得朋，东北丧朋。安贞吉。"},
};

// 白话解说（象义 + 行动建议）
static const char* HEX_TIP[8][8] = {
  {"刚健中正、自强不息，宜积极进取。忌刚愎自用、硬碰硬。", "如履虎尾，谨慎前行反能亨通。守礼守分，步步为营。", "同心协力、志同道合，宜合作共事。开诚布公，利涉大川。", "守正不妄为则吉，顺其自然。心存侥幸、逆理而行必有灾。", "阴气初生、不期而遇，防微杜渐。遇合需慎，勿被表象所惑。", "争讼耗神，宜止讼退让。利见大人决断，不宜涉险。", "时势不利，宜退避保全。退不是认输，是等待时机。", "上下不交、闭塞不通。宜守拙待变，不宜妄动。"},
  {"当断则断、去恶务尽。但须光明正大，不可意气用事。", "以和悦待人，朋友讲习。口舌需谨慎，悦而不谄。", "顺时而变、革故鼎新。变革取信于人，时机要成熟。", "随顺时势、不固执。但要有原则，不盲从。", "负担过重、栋梁将弯。需减负谨慎，独立不惧。", "处困守志、静待援助。有言不信，少说多做。", "以诚感人、两情相感。感应之道，贵在真诚。", "聚合人心、群贤毕至。宜祭祀诚敬，聚而不乱。"},
  {"光明丰盛、容民畜众。宜顺势而为，戒骄戒满。", "乖离不合，求同存异。小事可为，大事待合。", "依附正道、光明普照。柔顺中正，忌躁进。", "明断是非、除梗通阻。利于执法明刑，去邪务尽。", "鼎新立业、稳中求变。养贤用贤，成事在人和。", "事未成之时，谨慎收尾。差一步，不可松懈。", "旅居在外、守礼谦和。小事可成，宜慎行。", "上进有得、宜见大人。光明在望，稳步而升。"},
  {"阳刚壮盛，勿轻举妄动。壮而有礼，方为正。", "嫁娶有时，名分不正需慎。情虽合而位不当，宜守礼。", "盛极之时，防转衰。宜日中照，明而能断。", "雷动惊惧，处变不惊。恐惧修省，可保平安。", "持之以恒、守常为吉。变中守常，久而不替。", "解难脱困，宜速宜柔。坏事已过，宽以待人。", "小事可为，不宜大举。过犹不及，宜下不宜上。", "安乐和顺、宜备后患。欢愉有度，勿乐极生悲。"},
  {"小有积蓄，宜渐进。力量不足，蓄势待发。", "诚信感物、中正得人心。以诚立身，能涉大川。", "治家有序、先立规矩。各安其位，家和事兴。", "损上益下、见善则迁。利有攸往，宜行善积德。", "顺风而行、谦逊以进。小亨，宜见大人。", "涣散宜聚，化解隔阂。宜祭祀聚心，利涉大川。", "循序渐进、如水浸润。急于求成反不达。", "观照自省、以正示人。先观后动，诚意在先。"},
  {"待时而动、需耐心。有孚则光亨，利涉大川。", "节制有度、不可过。苦节伤身，适可而止。", "已成之事，守成防变。初吉终乱，居安思危。", "初创艰难、宜结盟。勿急进，利建侯。", "井养不穷、惠及他人。改邑不改井，守德不移。", "险中求稳、守信不移。习坎有孚，维心亨。", "遇险宜止、反省己身。利西南，宜求助大人。", "亲比相辅、择善而从。先问是非，后论亲疏。"},
  {"厚积待发、养贤蓄力。利贞，勿急用。", "减损有余、益于根本。诚心则元吉，二簋可用。", "修饰其表、更重实质。小利有攸往，文质相称。", "颐养之道、节制言语。观其所养，慎起居饮食。", "整饬积弊、革故鼎新。先甲后甲，先乱后治。", "启蒙受教、虚心求师。童蒙求我，不可再三渎。", "适可而止、安守本位。艮其背，不获其身。", "剥落衰败、不宜妄动。守本待时，静观其变。"},
  {"天地交泰、上下同心。小往大来，吉亨。", "临事以宽、教而后罚。元亨利贞，八月有凶。", "晦暗中守正、藏锋守拙。利艰贞，静待天亮。", "一阳来复、重头再来。七日来复，利有攸往。", "渐进上升、积小成大。南征吉，宜见大人。", "兴师用众、纪律为先。丈人吉，用师有名。", "谦德受益、低调为上。君子有终，谦则亨。", "厚德载物、顺时而承。利牝马之贞，先迷后得。"},
};

// ---------- 状态 ----------
static uint8_t s_lines = 0;
static uint8_t s_line[6];
static uint8_t s_moving[6];
static bool   s_done = false;
static int    s_page = 0;            // 0=卦象 1=本卦详解 2=变卦详解
static int    s_up = 0, s_low = 0;
static int    s_upB = 0, s_lowB = 0;
static bool   s_hasChange = false;

static float s_lastAcc = 0;
static uint32_t s_lastShake = 0;

static void resetCast() {
  s_lines = 0; s_done = false; s_page = 0;
  for (int i = 0; i < 6; i++) { s_line[i] = 0; s_moving[i] = 0; }
  s_hasChange = false;
}

static void castOneLine(uint8_t& yin_yang, uint8_t& moving) {
  int sum = 0;
  for (int i = 0; i < 3; i++) sum += (esp_random() % 2) ? 3 : 2;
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

// 自动换行画字，返回占用行数
static int drawWrap(const char* text, int x, int y, int w, uint8_t size, uint16_t col, int maxLines) {
  String s(text);
  int i = 0, line = 0, len = s.length();
  const int lh = (size >= 16) ? 19 : 14;
  while (i < len && line < maxLines) {
    String cur;
    while (i < len) {
      uint8_t c = (uint8_t)s[i];
      int st = 1;
      if ((c & 0xE0) == 0xC0) st = 2;
      else if ((c & 0xF0) == 0xE0) st = 3;
      else if ((c & 0xF8) == 0xF0) st = 4;
      if (i + st > len) st = 1;
      String nx = cur + s.substring(i, i + st);
      if (cur.length() > 0 && UI::textW(nx.c_str(), size) > w) break;
      cur = nx;
      i += st;
    }
    if (size >= 16) UI::t16(x, y + line * lh, cur.c_str(), col);
    else            UI::t12(x, y + line * lh, cur.c_str(), col);
    line++;
  }
  return line;
}

static void drawShake() {
  UI::starfield(millis());
  UI::title("易数  ·  六爻");

  const char* tip = s_lines == 0 ? "摇一摇开始起卦" : (s_lines < 6 ? "再摇一摇，续起下一爻" : "");
  UI::t12(8, 22, tip, UI::C_YELLOW);

  // 六爻：下标 0 = 初爻（画在最下）
  for (int n = 0; n < 6; n++) {
    int y = 40 + (5 - n) * 15;
    if (n < s_lines) {
      drawYao(n, 14, y, 86, s_line[n], s_moving[n], n == s_lines - 1);
    } else {
      UI::c().drawFastHLine(14, y + 2, 86, UI::C_DGRAY);
    }
  }

  UI::t12(112, 40 + 5 * 15, "初", UI::C_DIM);
  UI::t12(112, 40 + 0 * 15, "上", UI::C_DIM);

  UI::t16(132, 44, "静心", UI::C_WHITE);
  UI::t12(132, 66, "手持机身摇动", UI::C_DIM);
  UI::t12(132, 82, "每次得一爻", UI::C_DIM);
  UI::t12(132, 100, "共六爻成卦", UI::C_DIM);

  UI::statusBar("Opt 返回");
  UI::push();
}

// 文本页：标题 + 卦辞 + 白话
static void drawDetail(const char* head, const char* gua, const char* tip) {
  UI::starfield(millis());
  UI::title(head);
  int y = 23;
  int n = drawWrap(gua, 8, y, 224, 12, UI::C_YELLOW, 3);
  y += n * 14 + 4;
  drawWrap(tip, 8, y, 224, 12, UI::C_WHITE, 4);
}

static void drawResult() {
  if (s_page == 1) {
    char h[40];
    snprintf(h, sizeof(h), "本卦·%s", HEX_NAME[s_up][s_low]);
    drawDetail(h, HEX_GUA[s_up][s_low], HEX_TIP[s_up][s_low]);
    UI::statusBar("↑↓ 看变卦  Space 重摇");
    UI::push();
    return;
  }
  if (s_page == 2) {
    if (s_hasChange) {
      char h[40];
      snprintf(h, sizeof(h), "变卦·%s", HEX_NAME[s_upB][s_lowB]);
      drawDetail(h, HEX_GUA[s_upB][s_lowB], HEX_TIP[s_upB][s_lowB]);
      UI::statusBar("↑↓ 回卦象  Space 重摇");
      UI::push();
    } else {
      UI::starfield(millis());
      UI::title("无动爻");
      drawWrap("六爻皆静，无变卦。守本卦而研其义，静而不变，宜守成。", 8, 26, 224, 12, UI::C_WHITE, 4);
      UI::statusBar("↑↓ 回卦象  Space 重摇");
      UI::push();
    }
    return;
  }

  // ---- 页 0：卦象 ----
  UI::starfield(millis());
  char b[48];
  snprintf(b, sizeof(b), "易数  ·  %s", HEX_NAME[s_up][s_low]);
  UI::title(b);

  for (int i = 0; i < 6; i++) {
    drawYao(i, 10, 24 + (5 - i) * 15, 78, s_line[i], s_moving[i], false);
  }
  UI::t12(96, 24, "本卦", UI::C_DIM);
  UI::t16(120, 24, HEX_NAME[s_up][s_low], UI::C_YELLOW);

  int mv = 0;
  for (int i = 0; i < 6; i++) mv += s_moving[i];
  snprintf(b, sizeof(b), "动爻 %d 个", mv);
  UI::t12(120, 48, b, mv ? UI::C_RED : UI::C_DIM);

  UI::t12(120, 66, "↑↓ 看卦辞", UI::C_CYAN);
  UI::statusBar(s_hasChange ? "↑↓ 详解  有动爻 → 看变卦  Space 重摇" : "↑↓ 详解  无动爻  Space 重摇");
  UI::push();
}

void enter() {
  resetCast();
  s_lastAcc = 0;
  drawShake();
}

bool loop() {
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
        if (s_done) { s_page = 0; drawResult(); }
      }
    }
  }

  KeyEvt e;
  if (inputPoll(e)) {
    if (e.back) return false;
    if (s_done) {
      if (e.up || e.down) {
        s_page = (s_page + 1) % 3;
        Sound::key();
        drawResult();
      }
      if (e.space) { resetCast(); Sound::key(); drawShake(); }
    } else if (e.space) {
      uint8_t yy = 0, mv = 0;
      castOneLine(yy, mv);
      s_line[s_lines] = yy; s_moving[s_lines] = mv; s_lines++;
      Sound::key();
      if (s_lines >= 6) { finalize(); s_page = 0; drawResult(); } else drawShake();
    }
  }
  return true;
}

}  // namespace AppIChing
