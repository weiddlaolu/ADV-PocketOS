// ============ 界面层：星空背景、Windows 经典图标、中文文字 ============
#pragma once
#include <M5Unified.h>
#include "config.h"

namespace UI {

enum IconId {
  IC_TIME = 0, IC_MUSIC, IC_RADIO, IC_NET, IC_REMOTE,
  IC_ICHING, IC_GAME, IC_WEATHER, IC_CHAT, IC_FILE, IC_SET, IC_STOCK, IC_STEP
};

// Win95 经典配色
static const uint16_t C_GRAY   = 0xC618;  // 面板灰
static const uint16_t C_DGRAY  = 0x8410;  // 深灰阴影
static const uint16_t C_WHITE  = 0xFFFF;
static const uint16_t C_NAVY   = 0x0010;  // 标题蓝
static const uint16_t C_TEAL   = 0x0410;
static const uint16_t C_BLACK  = 0x0000;
static const uint16_t C_RED    = 0xF800;
static const uint16_t C_GREEN  = 0x07E0;
static const uint16_t C_BLUE   = 0x001F;
static const uint16_t C_YELLOW = 0xFFE0;
static const uint16_t C_ORANGE = 0xFD20;
static const uint16_t C_CYAN   = 0x07FF;
static const uint16_t C_BROWN  = 0xA145;
static const uint16_t C_DIM    = 0x7BEF;  // 次要文字

void init();                    // 初始化精灵与随机星空
void release();                 // 释放画布（媒体类 App 进入时让出堆）
void restore();                 // 重建画布（退出媒体类 App 时）
bool hasCanvas();               // 画布是否在（媒体播放时会释放）
M5Canvas& c();                  // 取精灵
void push();                    // 推送到屏
void starfield(uint32_t ms);    // 画星空背景（先调用）
void title(const char* txt);    // 顶部标题条
void statusBar(const char* right);
void statusBarScroll(const char* text, uint32_t ms);  // 太长时横向滚动
void wifiIcon(int x, int y, bool on);   // 联网状态小图标// 底部状态条，可传 nullptr
void icon(uint8_t id, int x, int y, bool selected, float scale = 1.0f);
void window(int x, int y, int w, int h, const char* title);

// 文字快捷
void t12(int x, int y, const char* s, uint16_t col = C_WHITE);
void t16(int x, int y, const char* s, uint16_t col = C_WHITE);
void t24(int x, int y, const char* s, uint16_t col = C_WHITE);
void tCenter(int y, const char* s, uint16_t col = C_WHITE, int size = 16);
int  textW(const char* s, int size = 16);

}  // namespace UI
