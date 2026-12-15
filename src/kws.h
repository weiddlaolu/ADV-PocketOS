// ============================================================
// kws.h —— 离线关键词识别（MFCC + DTW），不区分说话人
// 平台：ESP32-S3FN8 / 无 PSRAM / Arduino-ESP32 2.0.17
// 依赖：仅 M5Unified（麦克风）。不用 ESP-SR、不用 IDF 组件、无 PSRAM。
// ------------------------------------------------------------
// 原理：录音 0.8s(16kHz/16bit) → 预加重/汉明窗/512 点 FFT/26 组 Mel/DCT
//       → 每 10ms 一帧 13 维 MFCC（int8 量化）→ 与模板做 DTW
// 特点：模板是"这个词的发音样子"，不含声纹。同一模板可被不同人的
//       相似发音命中；但离模板发音越远（口音/语速）距离越大。
// ------------------------------------------------------------
// 内存：PCM 25.6KB + FFT 4KB + 窗/表 3KB ≈ 33KB（一次 malloc）
// 模板：每词 78 帧 × 13 维 = 1014B（+2B 头），存 NVS
// ============================================================
#pragma once
#include <Arduino.h>

namespace KWS {

static const int   SR        = 16000;
static const int   REC_MS    = 800;                      // 录音时长
static const int   REC_N     = SR * REC_MS / 1000;       // 12800 样本（25600 字节）
static const int   FRAME     = 400;                      // 25ms
static const int   HOP       = 160;                      // 10ms
static const int   NFFT      = 512;
static const int   N_MEL     = 26;
static const int   N_MFCC    = 13;
static const int   MAX_FR    = 80;                       // 最多 80 帧
static const int   TPL_FR    = (REC_N - FRAME) / HOP + 1; // 78
static const int   TPL_BYTES = TPL_FR * N_MFCC;          // 1014

// 初始化（算窗函数/Mel 边界/DCT 表）。返回 false 表示内存不足。
bool begin();

// 采集 REC_MS 毫秒并提取 MFCC。out 需 >= TPL_BYTES 字节；返回有效帧数。
int recordAndExtract(int8_t* out);

// 从已有 PCM 提取（调试用）
int mfccFromPcm(const int16_t* pcm, int n, int8_t* out);

// DTW 归一化距离（越小越像）。返回 int，取平均每帧每维的绝对差。
int dtwDistance(const int8_t* a, int na, const int8_t* b, int nb);

// 录音期间是否处于"正在采集"
bool isRecording();

  // 最近一次录音的 RMS（<25 视为没录到声音，0 表示未录）
  int lastRms();

}  // namespace KWS
