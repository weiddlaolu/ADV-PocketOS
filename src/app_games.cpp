#include <M5Unified.h>
#include "config.h"
#include "ui.h"
#include "input.h"
#include "sound.h"
#include "apps.h"
#include <M5Cardputer.h>
#include <math.h>

namespace AppGames {

static void frameTitle(const char* t, const char* right) {
  UI::starfield(millis());
  UI::title(t);
  if (right) UI::t12(SCREEN_W - UI::textW(right, 12) - 4, 1, right, UI::C_WHITE);
}

// ===================== 1. 贪食蛇 =====================
namespace Snake {
static const int GW = 20, GH = 9, CELL = 11, OX = 12, OY = 22;
static int s_body[GW * GH][2];
static int s_len, s_dx, s_dy, s_fx, s_fy, s_score, s_speed;
static bool s_dead;
static uint32_t s_tick;

static void reset() {
  s_len = 3; s_dx = 1; s_dy = 0; s_score = 0; s_dead = false; s_speed = 220;
  s_body[0][0] = 6; s_body[0][1] = 4;
  s_body[1][0] = 5; s_body[1][1] = 4;
  s_body[2][0] = 4; s_body[2][1] = 4;
  s_fx = 14; s_fy = 4; s_tick = millis();
}

static void draw() {
  char b[24];
  snprintf(b, sizeof(b), "分 %d", s_score);
  frameTitle("贪食蛇", b);
  UI::c().drawRect(OX - 2, OY - 2, GW * CELL + 4, GH * CELL + 4, UI::C_DGRAY);
  UI::c().fillRect(s_fx * CELL + OX + 1, s_fy * CELL + OY + 1, CELL - 2, CELL - 2, UI::C_RED);
  for (int i = 0; i < s_len; i++) {
    uint16_t col = (i == 0) ? UI::C_YELLOW : UI::C_GREEN;
    UI::c().fillRect(s_body[i][0] * CELL + OX + 1, s_body[i][1] * CELL + OY + 1, CELL - 2, CELL - 2, col);
  }
  if (s_dead) {
    UI::c().fillRect(30, 50, 180, 34, 0x18E3);
    UI::tCenter(56, "撞了  Enter 重来", UI::C_RED, 16);
  }
  UI::statusBar("←→↑↓ 转向   Opt 退出");
  UI::push();
}

static void step() {
  int nx = s_body[0][0] + s_dx, ny = s_body[0][1] + s_dy;
  if (nx < 0 || ny < 0 || nx >= GW || ny >= GH) { s_dead = true; Sound::err(); return; }
  for (int i = 0; i < s_len; i++)
    if (s_body[i][0] == nx && s_body[i][1] == ny) { s_dead = true; Sound::err(); return; }
  bool eat = (nx == s_fx && ny == s_fy);
  int nl = s_len + (eat ? 1 : 0);
  if (nl > GW * GH) nl = GW * GH;
  for (int i = nl - 1; i > 0; i--) { s_body[i][0] = s_body[i - 1][0]; s_body[i][1] = s_body[i - 1][1]; }
  s_body[0][0] = nx; s_body[0][1] = ny;
  s_len = nl;
  if (eat) {
    s_score += 10;
    if (s_speed > 90) s_speed -= 12;
    s_fx = esp_random() % GW;
    s_fy = esp_random() % GH;
    Sound::key();
  }
}

static void run() {
  reset();
  KeyEvt e;
  while (true) {
    if (inputPoll(e)) {
      if (e.back) return;
      if (e.ok && s_dead) reset();
      if (!s_dead) {
        if (e.left && s_dx == 0)  { s_dx = -1; s_dy = 0; }
        else if (e.right && s_dx == 0) { s_dx = 1; s_dy = 0; }
        else if (e.up && s_dy == 0)    { s_dx = 0; s_dy = -1; }
        else if (e.down && s_dy == 0)  { s_dx = 0; s_dy = 1; }
      }
      draw();
    }
    if (!s_dead && millis() - s_tick > (uint32_t)s_speed) {
      s_tick = millis();
      step();
      draw();
    }
    delay(6);
  }
}
}  // namespace Snake

// ===================== 2. 俄罗斯方块 =====================
namespace Tetris {
static const int BW = 10, BH = 15, CS = 7, BX = 6, BY = 18;
static uint8_t s_board[BH][BW];
static int s_px, s_py, s_rot, s_piece, s_score;
static uint32_t s_tick, s_drop;
static bool s_dead;

static const uint8_t PIECES[7][4][4] = {
  {{1,1,1,1},{0,0,0,0},{0,0,0,0},{0,0,0,0}},
  {{1,1,1,0},{0,1,0,0},{0,0,0,0},{0,0,0,0}},
  {{1,1,0,0},{1,1,0,0},{0,0,0,0},{0,0,0,0}},
  {{1,1,0,0},{0,1,1,0},{0,0,0,0},{0,0,0,0}},
  {{0,1,1,0},{1,1,0,0},{0,0,0,0},{0,0,0,0}},
  {{1,1,1,0},{1,0,0,0},{0,0,0,0},{0,0,0,0}},
  {{1,1,1,0},{0,0,1,0},{0,0,0,0},{0,0,0,0}}
};
static const uint16_t PCOL[8] = {0, 0x07FF, 0xF81F, 0xFFE0, 0x07E0, 0xF800, 0xFD20, 0x001F};

static void rotCell(int pc, int rot, uint8_t out[4][4]) {
  uint8_t cur[4][4], tmp[4][4];
  for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) cur[y][x] = PIECES[pc][y][x];
  for (int r = 0; r < rot; r++) {
    for (int y = 0; y < 4; y++)
      for (int x = 0; x < 4; x++) tmp[x][3 - y] = cur[y][x];
    for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) cur[y][x] = tmp[y][x];
  }
  for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) out[y][x] = cur[y][x];
}

static bool fits(int px, int py, int rot, int pc) {
  uint8_t m[4][4];
  rotCell(pc, rot, m);
  for (int y = 0; y < 4; y++)
    for (int x = 0; x < 4; x++) {
      if (!m[y][x]) continue;
      int bx = px + x, by = py + y;
      if (bx < 0 || bx >= BW || by >= BH) return false;
      if (by >= 0 && s_board[by][bx]) return false;
    }
  return true;
}

static void spawn() {
  s_piece = esp_random() % 7;
  s_rot = 0; s_px = 3; s_py = 0;
  if (!fits(s_px, s_py, s_rot, s_piece)) {
    s_px = 2;
    if (!fits(s_px, s_py, s_rot, s_piece)) { s_dead = true; Sound::err(); }
  }
}

static void lockPiece() {
  uint8_t m[4][4];
  rotCell(s_piece, s_rot, m);
  for (int y = 0; y < 4; y++)
    for (int x = 0; x < 4; x++) {
      if (!m[y][x]) continue;
      int bx = s_px + x, by = s_py + y;
      if (by >= 0 && by < BH && bx >= 0 && bx < BW) s_board[by][bx] = s_piece + 1;
    }
  int cleared = 0;
  for (int y = BH - 1; y >= 0; y--) {
    bool full = true;
    for (int x = 0; x < BW; x++) if (!s_board[y][x]) { full = false; break; }
    if (full) {
      cleared++;
      for (int yy = y; yy > 0; yy--)
        for (int x = 0; x < BW; x++) s_board[yy][x] = s_board[yy - 1][x];
      for (int x = 0; x < BW; x++) s_board[0][x] = 0;
      y++;
    }
  }
  if (cleared) {
    s_score += cleared * 100;
    if (s_drop > 140) s_drop -= 40;
    Sound::ok();
  }
  spawn();
}

static void draw() {
  char b[24];
  snprintf(b, sizeof(b), "分 %d", s_score);
  frameTitle("俄罗斯方块", b);
  UI::c().drawRect(BX - 2, BY - 2, BW * CS + 4, BH * CS + 4, UI::C_DGRAY);
  for (int y = 0; y < BH; y++)
    for (int x = 0; x < BW; x++)
      if (s_board[y][x])
        UI::c().fillRect(BX + x * CS, BY + y * CS, CS - 1, CS - 1, PCOL[s_board[y][x]]);

  if (!s_dead) {
    uint8_t m[4][4];
    rotCell(s_piece, s_rot, m);
    for (int y = 0; y < 4; y++)
      for (int x = 0; x < 4; x++)
        if (m[y][x]) {
          int bx = s_px + x, by = s_py + y;
          if (by >= 0) UI::c().fillRect(BX + bx * CS, BY + by * CS, CS - 1, CS - 1, PCOL[s_piece + 1]);
        }
  }

  UI::t12(96, 24, "下一个", UI::C_DIM);
  uint8_t m2[4][4];
  rotCell((s_piece + 1) % 7, 0, m2);
  for (int y = 0; y < 4; y++)
    for (int x = 0; x < 4; x++)
      if (m2[y][x]) UI::c().fillRect(96 + x * 9, 40 + y * 9, 8, 8, PCOL[(s_piece + 1) % 7 + 1]);
  UI::t12(96, 88, "←→ 移动", UI::C_DIM);
  UI::t12(96, 102, "↑ 旋转  ↓ 落", UI::C_DIM);

  if (s_dead) {
    UI::c().fillRect(40, 52, 160, 30, 0x18E3);
    UI::tCenter(58, "结束  Enter 重来", UI::C_RED, 16);
  }
  UI::statusBar("Opt 退出");
  UI::push();
}

static void reset() {
  memset(s_board, 0, sizeof(s_board));
  s_score = 0; s_dead = false; s_drop = 520; s_tick = millis();
  spawn();
}

static void run() {
  reset();
  KeyEvt e;
  while (true) {
    if (inputPoll(e)) {
      if (e.back) return;
      if (e.ok && s_dead) reset();
      if (!s_dead) {
        if (e.left && fits(s_px - 1, s_py, s_rot, s_piece)) s_px--;
        else if (e.right && fits(s_px + 1, s_py, s_rot, s_piece)) s_px++;
        else if (e.up) { int nr = (s_rot + 1) % 4; if (fits(s_px, s_py, nr, s_piece)) s_rot = nr; }
        else if (e.down && fits(s_px, s_py + 1, s_rot, s_piece)) s_py++;
      }
      draw();
    }
    if (!s_dead && millis() - s_tick > s_drop) {
      s_tick = millis();
      if (fits(s_px, s_py + 1, s_rot, s_piece)) s_py++;
      else lockPiece();
      draw();
    }
    delay(6);
  }
}
}  // namespace Tetris

// ===================== 3. 数字华容道（8 数码，3x3 空格） =====================
namespace Sudoku {
static uint8_t s_g[9];          // 1~8 是数字，0 是空格
static int s_blank = 8;
static int s_moves = 0;
static bool s_win = false;

static void shuffle() {
  for (int i = 0; i < 8; i++) s_g[i] = i + 1;
  s_g[8] = 0; s_blank = 8;
  // 从复原态随机走 300 步，保证一定有解
  for (int k = 0; k < 300; k++) {
    int r = s_blank / 3, c = s_blank % 3, cand[4], n = 0;
    if (r > 0) cand[n++] = s_blank - 3;
    if (r < 2) cand[n++] = s_blank + 3;
    if (c > 0) cand[n++] = s_blank - 1;
    if (c < 2) cand[n++] = s_blank + 1;
    int t = cand[random(n)];
    s_g[s_blank] = s_g[t]; s_g[t] = 0; s_blank = t;
  }
  bool ok = true;
  for (int i = 0; i < 8; i++) if (s_g[i] != i + 1) ok = false;
  if (ok) shuffle();
  s_moves = 0; s_win = false;
}

static bool solved() {
  for (int i = 0; i < 8; i++) if (s_g[i] != i + 1) return false;
  return true;
}

static void draw() {
  char b[24];
  snprintf(b, sizeof(b), "%d 步", s_moves);
  frameTitle("华容道", s_win ? "完成!" : b);
  const int CW = 62, CH = 32, GAP = 4, OX = 22, OY = 20;
  for (int i = 0; i < 9; i++) {
    int r = i / 3, c = i % 3;
    int x = OX + c * (CW + GAP), y = OY + r * (CH + GAP);
    if (s_g[i] == 0) {
      UI::c().drawRect(x, y, CW, CH, UI::C_DGRAY);
    } else {
      UI::c().fillRect(x, y, CW, CH, (s_g[i] == i + 1) ? UI::C_TEAL : 0x2945);
      char t[4]; snprintf(t, sizeof(t), "%d", s_g[i]);
      int tw = UI::textW(t, 16);
      UI::t16(x + (CW - tw) / 2, y + 8, t, UI::C_WHITE);
    }
  }
  if (s_win) {
    UI::c().fillRect(40, 52, 160, 30, 0x18E3);
    UI::tCenter(62, "排好了 Enter 重来", UI::C_GREEN, 16);
  }
  UI::statusBar("←→↑↓ 移动空格");
  UI::push();
}

static void moveBlank(int dr, int dc) {
  if (s_win) return;
  int r = s_blank / 3, c = s_blank % 3;
  int nr = r + dr, nc = c + dc;
  if (nr < 0 || nr > 2 || nc < 0 || nc > 2) return;
  int t = nr * 3 + nc;
  s_g[s_blank] = s_g[t]; s_g[t] = 0; s_blank = t;
  s_moves++;
  Sound::key();
  if (solved()) { s_win = true; Sound::ok(); }
}

static void run() {
  shuffle();
  KeyEvt e;
  while (true) {
    if (inputPoll(e)) {
      if (e.back) return;
      if (e.up)         moveBlank(-1, 0);
      else if (e.down)  moveBlank(1, 0);
      else if (e.left)  moveBlank(0, -1);
      else if (e.right) moveBlank(0, 1);
      else if (e.ok && s_win) shuffle();
      draw();
    }
    delay(16);
  }
}
}  // namespace Sudoku

// ===================== 4. 打砖块 =====================
namespace Break {
static const int COLS = 10, ROWS = 4, PW = 46, PH = 5;
static uint8_t s_brick[ROWS][COLS];
static float s_px, s_bx, s_by, s_vx, s_vy;
static int s_score, s_lives;
static bool s_over, s_clear;

static void reset() {
  for (int r = 0; r < ROWS; r++)
    for (int c = 0; c < COLS; c++) s_brick[r][c] = 1;
  s_px = 100; s_bx = 120; s_by = 70; s_vx = 2.2f; s_vy = -2.6f;
  s_score = 0; s_lives = 3; s_over = false; s_clear = false;
}

static void draw() {
  char b[24];
  snprintf(b, sizeof(b), "%d 命 %d", s_lives, s_score);
  frameTitle("打砖块", b);
  for (int r = 0; r < ROWS; r++)
    for (int c = 0; c < COLS; c++)
      if (s_brick[r][c])
        UI::c().fillRect(4 + c * 23, 22 + r * 9, 21, 7, (r % 2) ? UI::C_CYAN : UI::C_ORANGE);
  UI::c().fillRect((int)s_px, 124, PW, PH, UI::C_WHITE);
  UI::c().fillCircle((int)s_bx, (int)s_by, 3, UI::C_YELLOW);
  if (s_over) {
    UI::c().fillRect(40, 56, 160, 30, 0x18E3);
    UI::tCenter(62, "结束  Enter 重来", UI::C_RED, 16);
  }
  if (s_clear) {
    UI::c().fillRect(40, 56, 160, 30, 0x18E3);
    UI::tCenter(62, "通关!  Enter 再来", UI::C_GREEN, 16);
  }
  UI::statusBar("←→ 移动（可长按）");
  UI::push();
}

static void phys() {
  s_bx += s_vx; s_by += s_vy;
  if (s_bx < 4) { s_bx = 4; s_vx = -s_vx; }
  if (s_bx > 236) { s_bx = 236; s_vx = -s_vx; }
  if (s_by < 20) { s_by = 20; s_vy = -s_vy; }
  // 挡板
  if (s_by > 120 && s_by < 130 && s_bx > s_px - 2 && s_bx < s_px + PW + 2) {
    s_by = 120; s_vy = -fabsf(s_vy);
    s_vx = (s_bx - (s_px + PW / 2)) / (PW / 2) * 2.6f;
  }
  if (s_by > 140) {
    s_lives--;
    if (s_lives <= 0) { s_over = true; Sound::err(); return; }
    s_bx = 120; s_by = 70; s_vx = 2.2f; s_vy = -2.6f; s_px = 100;
    Sound::err();
  }
  // 砖块
  for (int r = 0; r < ROWS; r++)
    for (int c = 0; c < COLS; c++) {
      if (!s_brick[r][c]) continue;
      int bx = 4 + c * 23, by = 22 + r * 9;
      if (s_bx > bx && s_bx < bx + 21 && s_by > by && s_by < by + 7) {
        s_brick[r][c] = 0;
        s_score += 10;
        s_vy = -s_vy;
        Sound::key();
        return;
      }
    }
  bool any = false;
  for (int r = 0; r < ROWS; r++)
    for (int c = 0; c < COLS; c++) if (s_brick[r][c]) any = true;
  if (!any && !s_clear) { s_clear = true; Sound::ok(); }
}

static void run() {
  reset();
  KeyEvt e;
  while (true) {
    if (inputPoll(e)) {
      if (e.back) return;
      if (e.ok && (s_over || s_clear)) reset();
      draw();
    }
    // 按住左右键连续移动（每帧 ~6px，60fps 下相当于 360px/s，够跟手）
    {
      auto ks = M5Cardputer.Keyboard.keysState();
      bool hl = false, hr = false;
      for (auto c : ks.word) {
        uint8_t k = (uint8_t)c;
        if (k == ',' || k == 0x4F) hl = true;
        if (k == '/' || k == 0x52) hr = true;
      }
      if (hl) s_px = max(0.0f, s_px - 6);
      if (hr) s_px = min((float)(SCREEN_W - PW), s_px + 6);
    }
    // 已移除陀螺仪自动移动：机身稍一倾斜挡板就自己跑，改为纯按键控制
    if (!s_over && !s_clear) { phys(); draw(); }
    delay(16);
  }
}
}  // namespace Break

// ===================== 子菜单 =====================
static const char* GNAMES[4] = {"贪食蛇", "俄罗斯方块", "华容道", "打砖块"};
static const uint8_t GICON[4] = {4, 2, 1, 5};

static void drawMenu(int sel) {
  UI::starfield(millis());
  UI::title("游戏");
  for (int i = 0; i < 4; i++) {
    int y = 20 + i * 22;
    if (i == sel) UI::c().fillRect(2, y - 2, 236, 20, UI::C_TEAL);
    UI::t16(12, y + 1, GNAMES[i], i == sel ? UI::C_YELLOW : UI::C_WHITE);
  }
  UI::statusBar("↑↓ 选择   Enter 开始");
  UI::push();
}

void enter() {}

bool loop() {
  static bool inMenu = true;
  static int sel = 0;
  if (inMenu) {
    drawMenu(sel);
    KeyEvt e;
    while (true) {
      if (!inputPoll(e)) { delay(10); continue; }
      if (e.back) return false;
      if (e.up) { sel = (sel + 3) % 4; Sound::key(); drawMenu(sel); }
      else if (e.down) { sel = (sel + 1) % 4; Sound::key(); drawMenu(sel); }
      else if (e.ok) {
        switch (sel) {
          case 0: Snake::run(); break;
          case 1: Tetris::run(); break;
          case 2: Sudoku::run(); break;
          case 3: Break::run(); break;
        }
        drawMenu(sel);
      }
    }
  }
  return true;
}

}  // namespace AppGames
