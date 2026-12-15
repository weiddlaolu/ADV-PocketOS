// ============================================================
// voice_assist.h —— 全局语音助手（常驻主循环，不占 APPS 表）
// 平台：ESP32-S3FN8 / 8MB Flash / 无 PSRAM
// 依赖：kws.*（本地 MFCC+DTW）、include/voice.h（仅用于音频忙检测）、
//       本工程 UI::、M5Cardputer（读 Ctrl）
// ------------------------------------------------------------
// 用法（main.cpp 里三处）：
//   1) #include "voice_assist.h"
//   2) VA::init();                       // setup() 里一次
//   3) if (VA::tick(s_cur)) {            // 主循环 / openApp 循环里每帧
//        int t = VA::target();
//        if (t >= 0) { s_cur = t; openApp(s_cur); }
//        else        { /* 未命中，回菜单 */ }
//      }
// 说明：tick() 只在 Ctrl 上升沿时接管（录音 0.8s + 识别），其余帧立即返回 false，
//       不阻塞、不重绘，对现有 App 零侵入。
// ============================================================
#pragma once
#include <Arduino.h>

namespace VA {

bool init();                 // 一次性初始化（KWS 内存/NVS 打开）

// 主循环每帧调用。
// 返回值：false = 什么都没发生（绝大多数帧）；
//         true  = 本次唤醒已处理完，用 target() 取结果。
bool tick();

int  target();               // >=0：要切的 App 下标；-1：未命中，应回菜单
bool busy();                 // 是否正在录音/识别（此期间不要切 App）

}  // namespace VA
