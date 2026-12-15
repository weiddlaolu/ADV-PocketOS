#include "ui.h"
#include <M5Unified.h>
#include "net.h"

namespace UI {

static M5Canvas s_canvas(&M5.Display);

struct Star { uint8_t x, y, b, ph; };
static Star s_stars[STAR_COUNT];

void init() {
  s_canvas.setColorDepth(16);
  s_canvas.createSprite(SCREEN_W, SCREEN_H);
  randomSeed(esp_random());
  for (int i = 0; i < STAR_COUNT; i++) {
    s_stars[i].x = random(0, SCREEN_W);
    s_stars[i].y = random(0, SCREEN_H);
    s_stars[i].b = random(40, 210);
    s_stars[i].ph = random(0, 255);
  }
}

M5Canvas& c() { return s_canvas; }
void push() { if (s_canvas.getBuffer()) s_canvas.pushSprite(0, 0); }

// 媒体类 App 进入时释放 65KB 画布，把堆让给音频解码缓冲
void release() {
  if (s_canvas.getBuffer()) s_canvas.deleteSprite();
}
// 退出媒体类 App 后重建（并重画背景由调用方负责）
bool hasCanvas() { return s_canvas.getBuffer() != nullptr; }
void restore() {
  if (!s_canvas.getBuffer()) {
    s_canvas.createSprite(M5.Display.width(), M5.Display.height());
    s_canvas.setTextWrap(false);
  }
}

// ---------- 星空 ----------
void starfield(uint32_t ms) {
  s_canvas.fillSprite(C_BLACK);

  // 闪烁亮度按 5Hz 量化，避免每帧算 sinf
  static uint32_t s_twAt = 0;
  static uint8_t  s_tw[STAR_COUNT];
  if (ms - s_twAt > 180) {
    s_twAt = ms;
    const float ph = ms * 0.0018f;
    for (int i = 0; i < STAR_COUNT; i++) {
      int tw = (int)(s_stars[i].b * (0.72f + 0.28f * sinf(ph + s_stars[i].ph * 0.024f)));
      if (tw < 12) tw = 12;
      s_tw[i] = (uint8_t)tw;
    }
    // 银河带静态化：只算一次
    static bool s_bandDone = false;
    static int16_t s_bandY[SCREEN_W];
    if (!s_bandDone) {
      for (int x = 0; x < SCREEN_W; x += 3)
        s_bandY[x] = (int16_t)(24 + (int)(6 * sinf(x * 0.05f)));
      s_bandDone = true;
    }
  }

  for (int i = 0; i < STAR_COUNT; i++) {
    uint8_t tw = s_tw[i];
    uint16_t col = s_canvas.color565(tw, tw, tw > 200 ? 255 : tw + 20);
    s_canvas.drawPixel(s_stars[i].x, s_stars[i].y, col);
    if (s_stars[i].b > 200) {
      s_canvas.drawPixel(s_stars[i].x + 1, s_stars[i].y, s_canvas.color565(tw / 3, tw / 3, tw / 3));
    }
  }

  static bool s_band2 = false;
  static int16_t s_by[SCREEN_W];
  if (!s_band2) {
    for (int x = 0; x < SCREEN_W; x += 3) s_by[x] = (int16_t)(24 + (int)(6 * sinf(x * 0.05f)));
    s_band2 = true;
  }
  for (int x = 0; x < SCREEN_W; x += 3)
    s_canvas.drawPixel(x, s_by[x], s_canvas.color565(18, 18, 30));
}

// ---------- 文字 ----------
static void setF(int size) {
  if (size <= 12)      s_canvas.setFont(&fonts::efontCN_12);
  else if (size <= 16) s_canvas.setFont(&fonts::efontCN_16);
  else                 s_canvas.setFont(&fonts::efontCN_24);
}
void t12(int x, int y, const char* s, uint16_t col) { s_canvas.setFont(&fonts::efontCN_12); s_canvas.setTextColor(col); s_canvas.drawString(s, x, y); }
void t16(int x, int y, const char* s, uint16_t col) { s_canvas.setFont(&fonts::efontCN_16); s_canvas.setTextColor(col); s_canvas.drawString(s, x, y); }
void t24(int x, int y, const char* s, uint16_t col) { s_canvas.setFont(&fonts::efontCN_24); s_canvas.setTextColor(col); s_canvas.drawString(s, x, y); }

int textW(const char* s, int size) { setF(size); return s_canvas.textWidth(s); }

void tCenter(int y, const char* s, uint16_t col, int size) {
  setF(size);
  int w = s_canvas.textWidth(s);
  s_canvas.setTextColor(col);
  s_canvas.drawString(s, (SCREEN_W - w) / 2, y);
}

// ---------- 标题条 ----------
void title(const char* txt) {
  s_canvas.fillRect(0, 0, SCREEN_W, 16, C_NAVY);
  // 标题下渐变装饰线（左深右亮的青色）
  for (int x = 0; x < SCREEN_W; x++) {
    uint8_t g = (uint8_t)(90 + x * 120 / SCREEN_W);
    uint16_t c = s_canvas.color565(0, g, 200);
    s_canvas.drawPixel(x, 16, c);
    s_canvas.drawPixel(x, 17, c);
  }
  t12(4, 1, txt, C_WHITE);
}

void wifiIcon(int x, int y, bool on) {
  uint16_t col = on ? C_GREEN : C_DGRAY;
  s_canvas.fillRect(x,     y + 5, 2, 3, col);
  s_canvas.fillRect(x + 4, y + 3, 2, 5, col);
  s_canvas.fillRect(x + 8, y,     2, 8, col);
  if (!on) s_canvas.drawLine(x, y + 9, x + 11, y - 1, C_RED);
}

void statusBar(const char* right) {
  s_canvas.fillRect(0, SCREEN_H - 14, SCREEN_W, 14, 0x0841);   // 状态栏底色
  s_canvas.drawFastHLine(0, SCREEN_H - 14, SCREEN_W, 0x0320);
  wifiIcon(3, SCREEN_H - 14, Net::online());
  if (right) {
    int w = textW(right, 12);
    t12(SCREEN_W - w - 4, SCREEN_H - 13, right, C_DIM);
  }
}

void statusBarScroll(const char* text, uint32_t ms) {
  statusBar(nullptr);
  if (!text || !text[0]) return;
  int w = textW(text, 12);
  int avail = SCREEN_W - 8;
  if (w <= avail) { t12(4, SCREEN_H - 13, text, C_DIM); return; }
  int gap = 28;
  uint32_t period = (uint32_t)(w + gap);
  int off = (int)((ms / 35) % period);            // 每 35ms 滚 1px
  s_canvas.setClipRect(0, SCREEN_H - 14, SCREEN_W, 14);
  t12(SCREEN_W - off, SCREEN_H - 13, text, C_DIM);
  s_canvas.clearClipRect();
}

// ---------- 经典窗口框 ----------
void window(int x, int y, int w, int h, const char* t) {
  s_canvas.fillRect(x, y, w, h, C_GRAY);
  s_canvas.drawRect(x, y, w, h, C_WHITE);
  s_canvas.drawFastVLine(x, y, h, C_WHITE);
  s_canvas.drawFastHLine(x, y, w, C_WHITE);
  s_canvas.drawFastVLine(x + w - 1, y, h, C_DGRAY);
  s_canvas.drawFastHLine(x, y + h - 1, w, C_DGRAY);
  if (t) {
    s_canvas.fillRect(x + 2, y + 2, w - 4, 13, C_NAVY);
    t12(x + 5, y + 2, t, C_WHITE);
  }
}

// ---------- 9 个经典图标 ----------
static void icoTime(int cx, int cy, float k) {
  int r = (int)(15 * k);
  s_canvas.fillCircle(cx, cy, r, C_GRAY);
  s_canvas.drawCircle(cx, cy, r, C_WHITE);
  s_canvas.drawCircle(cx, cy, r + 1, C_DGRAY);
  s_canvas.fillCircle(cx, cy, r - 3, C_WHITE);
  s_canvas.drawLine(cx, cy, cx, cy - (r - 5), C_BLACK);
  s_canvas.drawLine(cx, cy, cx + (r - 6), cy + 2, C_NAVY);
  s_canvas.fillCircle(cx, cy, 2, C_RED);
}
static void icoMusic(int cx, int cy, float k) {
  int s = (int)(14 * k);
  s_canvas.fillCircle(cx - s / 3, cy + s / 2, s / 4 + 1, C_BLUE);
  s_canvas.fillRect(cx - s / 3 + 3, cy - s / 2, 3, s, C_BLUE);
  s_canvas.drawLine(cx - s / 3 + 3, cy - s / 2, cx + s / 2, cy - s / 2 - 2, C_BLUE);
  s_canvas.drawLine(cx + s / 2, cy - s / 2 - 2, cx + s / 2, cy + s / 3, C_BLUE);
  s_canvas.fillCircle(cx + s / 2, cy + s / 3, s / 5 + 1, C_BLUE);
}
static void icoRadio(int cx, int cy, float k) {
  int w = (int)(28 * k), h = (int)(18 * k);
  s_canvas.fillRect(cx - w / 2, cy - h / 2 + 2, w, h, C_BROWN);
  s_canvas.drawRect(cx - w / 2, cy - h / 2 + 2, w, h, C_WHITE);
  s_canvas.drawLine(cx - w / 2 + 4, cy - h / 2 + 2, cx + w / 2 - 2, cy - h / 2 - 6, C_GRAY);
  s_canvas.fillCircle(cx + w / 2 - 4, cy + 2, 4, C_GRAY);
  for (int i = 0; i < 5; i++)
    s_canvas.drawFastVLine(cx - w / 2 + 3 + i * 2, cy + h / 2 - 3, 3, C_WHITE);
}
static void icoNet(int cx, int cy, float k) {
  int w = (int)(26 * k), h = (int)(16 * k);
  s_canvas.fillRect(cx - w / 2, cy - h / 2 - 4, w, h, C_GRAY);
  s_canvas.drawRect(cx - w / 2, cy - h / 2 - 4, w, h, C_WHITE);
  s_canvas.fillRect(cx - w / 2 + 2, cy - h / 2 - 2, w - 4, h - 4, C_NAVY);
  s_canvas.fillRect(cx - 6, cy + h / 2 - 4, 12, 3, C_GRAY);
  for (int i = 0; i < 4; i++) {
    int bh = (int)((3 + i * 3) * k);
    s_canvas.fillRect(cx + 8 + i * 5, cy + 10 - bh, 3, bh, i == 3 ? C_GREEN : C_GRAY);
  }
}
static void icoRemote(int cx, int cy, float k) {
  int w = (int)(14 * k), h = (int)(28 * k);
  s_canvas.fillRect(cx - w / 2, cy - h / 2, w, h, C_GRAY);
  s_canvas.drawRect(cx - w / 2, cy - h / 2, w, h, C_WHITE);
  s_canvas.fillCircle(cx, cy - h / 2 + 5, 3, C_RED);
  s_canvas.fillRect(cx - 3, cy - 4, 6, 3, C_WHITE);
  s_canvas.fillCircle(cx, cy + 4, 2, C_NAVY);
  s_canvas.fillCircle(cx, cy + 10, 2, C_NAVY);
}
static void icoIChing(int cx, int cy, float k) {
  int r = (int)(15 * k);
  s_canvas.fillCircle(cx, cy, r, C_BLACK);
  s_canvas.drawCircle(cx, cy, r, C_GRAY);
  // 半个白
  for (int y = -r; y <= r; y++) {
    int half = (int)sqrtf((float)(r * r - y * y));
    if (y < 0) s_canvas.drawFastHLine(cx, cy + y, half, C_WHITE);
    else       s_canvas.drawFastHLine(cx - half, cy + y, half, C_WHITE);
  }
  s_canvas.fillCircle(cx, cy - r / 2, r / 3, C_WHITE);
  s_canvas.fillCircle(cx, cy + r / 2, r / 3, C_BLACK);
}
static void icoGame(int cx, int cy, float k) {
  int w = (int)(28 * k), h = (int)(16 * k);
  s_canvas.fillRoundRect(cx - w / 2, cy - h / 2, w, h, 6, C_DGRAY);
  s_canvas.drawRoundRect(cx - w / 2, cy - h / 2, w, h, 6, C_WHITE);
  s_canvas.fillRect(cx - 8, cy - 1, 9, 3, C_BLACK);
  s_canvas.fillRect(cx - 4, cy - 5, 3, 9, C_BLACK);
  s_canvas.fillCircle(cx + 6, cy - 3, 3, C_RED);
  s_canvas.fillCircle(cx + 10, cy + 3, 3, C_YELLOW);
}
static void icoWeather(int cx, int cy, float k) {
  int r = (int)(9 * k);
  s_canvas.fillCircle(cx + 6, cy - 5, r, C_YELLOW);
  for (int i = 0; i < 8; i++) {
    float a = i * 0.785f;
    s_canvas.drawLine(cx + 6 + (int)((r + 2) * cosf(a)), cy - 5 + (int)((r + 2) * sinf(a)),
                      cx + 6 + (int)((r + 5) * cosf(a)), cy - 5 + (int)((r + 5) * sinf(a)), C_YELLOW);
  }
  int w = (int)(24 * k);
  s_canvas.fillCircle(cx - 6, cy + 6, (int)(6 * k), C_WHITE);
  s_canvas.fillCircle(cx + 1, cy + 3, (int)(8 * k), C_WHITE);
  s_canvas.fillCircle(cx + 8, cy + 6, (int)(6 * k), C_WHITE);
  s_canvas.fillRect(cx - 6, cy + 6, 20, (int)(6 * k), C_WHITE);
}
static void icoChat(int cx, int cy, float k) {
  int w = (int)(20 * k), h = (int)(13 * k);
  s_canvas.fillRoundRect(cx - w / 2, cy - h, w, h, 3, C_GREEN);
  s_canvas.drawRoundRect(cx - w / 2, cy - h, w, h, 3, C_WHITE);
  s_canvas.fillTriangle(cx - 4, cy, cx + 2, cy, cx - 2, cy + 5, C_GREEN);
  s_canvas.fillRoundRect(cx - w / 2 + 6, cy, w, h, 3, C_CYAN);
  s_canvas.drawRoundRect(cx - w / 2 + 6, cy, w, h, 3, C_WHITE);
}

static void icoFile(int cx, int cy, float k) {
  int w = (int)(20 * k), h = (int)(14 * k);
  s_canvas.fillRect(cx - w / 2, cy - h + 2, w, h, C_YELLOW);
  s_canvas.fillRect(cx - w / 2, cy - h - 1, (int)(w * 0.45), 4, C_YELLOW);
  s_canvas.drawRect(cx - w / 2, cy - h + 2, w, h, C_WHITE);
  for (int i = 0; i < 3; i++)
    s_canvas.drawFastHLine(cx - w / 2 + 3, cy - h + 6 + i * 3, w - 6, C_NAVY);
}

static void icoGear(int cx, int cy, float k) {
  int r = (int)(8 * k);
  for (int i = 0; i < 8; i++) {
    float a = i * 0.7854f;
    int x1 = cx + (int)(cosf(a) * (r + 3)), y1 = cy + (int)(sinf(a) * (r + 3));
    s_canvas.fillRect(x1 - 2, y1 - 2, 4, 4, C_CYAN);
  }
  s_canvas.fillCircle(cx, cy, r, C_GRAY);
  s_canvas.drawCircle(cx, cy, r, C_WHITE);
  s_canvas.fillCircle(cx, cy, (int)(r * 0.42f), C_NAVY);
}

static void icoStock(int cx, int cy, float k) {
  // 三根柱状线 + 一根折线，表示行情
  int w = (int)(4 * k), gap = (int)(7 * k);
  int x0 = cx - (int)(10 * k), y0 = cy + (int)(8 * k);
  int h1 = (int)(10 * k), h2 = (int)(16 * k), h3 = (int)(22 * k);
  s_canvas.fillRect(x0,        y0 - h1, w, h1, C_GREEN);
  s_canvas.fillRect(x0 + gap,  y0 - h2, w, h2, C_RED);
  s_canvas.fillRect(x0+gap*2,  y0 - h3, w, h3, C_RED);
  s_canvas.drawFastHLine(x0 - 2, y0, (int)(26 * k), C_DIM);
}

static void icoStep(int cx, int cy, float k) {
  // 行走的人：头 + 躯干 + 双腿 + 双臂
  int r = (int)(4 * k);
  s_canvas.fillCircle(cx, cy - (int)(13 * k), r, C_YELLOW);
  s_canvas.drawLine(cx, cy - (int)(8 * k), cx, cy + (int)(2 * k), C_WHITE);
  s_canvas.drawLine(cx, cy + (int)(2 * k), cx - (int)(6 * k), cy + (int)(11 * k), C_WHITE);
  s_canvas.drawLine(cx, cy + (int)(2 * k), cx + (int)(6 * k), cy + (int)(11 * k), C_WHITE);
  s_canvas.drawLine(cx, cy - (int)(5 * k), cx - (int)(8 * k), cy + (int)(2 * k), C_CYAN);
  s_canvas.drawLine(cx, cy - (int)(5 * k), cx + (int)(8 * k), cy + (int)(2 * k), C_CYAN);
}

void icon(uint8_t id, int x, int y, bool selected, float scale) {
  int cx = x, cy = y;
  if (selected) {
    s_canvas.fillRect(cx - 22, cy - 22, 44, 44, C_TEAL);
    s_canvas.drawRect(cx - 22, cy - 22, 44, 44, C_CYAN);
    s_canvas.drawRect(cx - 21, cy - 21, 42, 42, C_NAVY);
  }
  switch (id) {
    case IC_TIME:    icoTime(cx, cy, scale); break;
    case IC_MUSIC:   icoMusic(cx, cy, scale); break;
    case IC_RADIO:   icoRadio(cx, cy, scale); break;
    case IC_NET:     icoNet(cx, cy, scale); break;
    case IC_REMOTE:  icoRemote(cx, cy, scale); break;
    case IC_ICHING:  icoIChing(cx, cy, scale); break;
    case IC_GAME:    icoGame(cx, cy, scale); break;
    case IC_WEATHER: icoWeather(cx, cy, scale); break;
    case IC_CHAT:    icoChat(cx, cy, scale); break;
    case IC_FILE:    icoFile(cx, cy, scale); break;
    case IC_SET:     icoGear(cx, cy, scale); break;
    case IC_STOCK:   icoStock(cx, cy, scale); break;
    case IC_STEP:    icoStep(cx, cy, scale); break;
  }
}

}  // namespace UI
