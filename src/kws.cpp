// ============================================================
// kws.cpp —— MFCC + DTW 关键词识别实现（无 ESP-SR / 无 PSRAM）
// ============================================================
#include "kws.h"
#include <M5Unified.h>
#include <math.h>
#include <string.h>

namespace KWS {

// ---------------- 静态表 ----------------
static float   s_win[FRAME];          // 汉明窗         400 × 4 = 1600 B
static float   s_dct[N_MFCC][N_MEL];  // DCT-II 表      13×26×4 = 1352 B
static int16_t s_melLo[N_MEL], s_melHi[N_MEL];   // Mel 三角边界（bin）
static float   s_melW[N_MEL][24];     // 每个三角最多覆盖 24 个 bin 的权重（稀疏）
static uint8_t s_melCnt[N_MEL];

static int16_t* s_pcm = nullptr;      // 25600 B
static float    s_re[NFFT], s_im[NFFT];  // 4 KB
static float    s_frame[NFFT];        // 2 KB
static float    s_melE[N_MEL];

static bool     s_ready = false;
static int      s_lastRms = 0;
static bool     s_recording = false;

// ---------------- FFT（radix-2 迭代） ----------------
static void fft(float* re, float* im, int n) {
  for (int i = 1, j = 0; i < n; i++) {
    int bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) {
      float t = re[i]; re[i] = re[j]; re[j] = t;
      t = im[i]; im[i] = im[j]; im[j] = t;
    }
  }
  for (int len = 2; len <= n; len <<= 1) {
    float ang = -2.0f * (float)M_PI / (float)len;
    float wr = cosf(ang), wi = sinf(ang);
    int half = len >> 1;
    for (int i = 0; i < n; i += len) {
      float cr = 1.0f, ci = 0.0f;
      for (int k = 0; k < half; k++) {
        float ur = re[i + k], ui = im[i + k];
        float vr = re[i + k + half] * cr - im[i + k + half] * ci;
        float vi = re[i + k + half] * ci + im[i + k + half] * cr;
        re[i + k] = ur + vr;        im[i + k] = ui + vi;
        re[i + k + half] = ur - vr; im[i + k + half] = ui - vi;
        float nr = cr * wr - ci * wi;
        ci = cr * wi + ci * wr;
        cr = nr;
      }
    }
  }
}

// ---------------- 初始化 ----------------
bool begin() {
  if (s_ready) return true;


  // 汉明窗
  for (int i = 0; i < FRAME; i++)
    s_win[i] = 0.54f - 0.46f * cosf(2.0f * (float)M_PI * i / (FRAME - 1));

  // Mel 边界（0 ~ SR/2）
  float melMax = 1125.0f * logf(1.0f + (SR * 0.5f) / 700.0f);
  int bins[N_MEL + 2];
  for (int i = 0; i < N_MEL + 2; i++) {
    float mel = melMax * i / (float)(N_MEL + 1);
    float hz = 700.0f * (expf(mel / 1125.0f) - 1.0f);
    int b = (int)((NFFT + 1) * hz / (float)SR);
    if (b < 0) b = 0;
    if (b > NFFT / 2) b = NFFT / 2;
    bins[i] = b;
  }

  // 稀疏三角权重
  for (int m = 0; m < N_MEL; m++) {
    int lo = bins[m], ce = bins[m + 1], hi = bins[m + 2];
    s_melLo[m] = (int16_t)lo;
    s_melHi[m] = (int16_t)hi;
    int cnt = 0;
    for (int b = lo; b <= hi && cnt < 24; b++) {
      float w;
      if (b <= ce) w = (ce == lo) ? 0.0f : (float)(b - lo) / (float)(ce - lo);
      else         w = (hi == ce) ? 0.0f : (float)(hi - b) / (float)(hi - ce);
      s_melW[m][cnt] = w;
      cnt++;
    }
    s_melCnt[m] = (uint8_t)cnt;
  }

  // DCT-II 表
  for (int k = 0; k < N_MFCC; k++)
    for (int m = 0; m < N_MEL; m++)
      s_dct[k][m] = cosf((float)M_PI * k * (m + 0.5f) / (float)N_MEL);

  s_ready = true;
  return true;
}

// ---------------- PCM → MFCC ----------------
int mfccFromPcm(const int16_t* pcm, int n, int8_t* out) {
  if (!s_ready || !pcm || !out) return 0;

  int frames = (n - FRAME) / HOP + 1;
  if (frames <= 0) return 0;
  if (frames > MAX_FR) frames = MAX_FR;

  float prev = (float)pcm[0];

  for (int f = 0; f < frames; f++) {
    int off = f * HOP;

    // 预加重 + 加窗
    for (int i = 0; i < NFFT; i++) {
      if (i < FRAME) {
        float x = (float)pcm[off + i];
        float y = x - 0.97f * prev;
        prev = x;
        s_frame[i] = y * s_win[i];
      } else {
        s_frame[i] = 0.0f;
      }
      s_re[i] = s_frame[i];
      s_im[i] = 0.0f;
    }

    fft(s_re, s_im, NFFT);

    // 功率谱 + Mel 滤波
    for (int m = 0; m < N_MEL; m++) {
      float sum = 0.0f;
      int lo = s_melLo[m], cnt = s_melCnt[m];
      for (int c = 0; c < cnt; c++) {
        int b = lo + c;
        if (b > NFFT / 2) break;
        float pw = s_re[b] * s_re[b] + s_im[b] * s_im[b];
        sum += pw * s_melW[m][c];
      }
      s_melE[m] = logf(sum + 1e-6f);
    }

    // DCT → 13 维，量化 int8（×8 后截断，动态范围足够）
    for (int k = 0; k < N_MFCC; k++) {
      float v = 0.0f;
      for (int m = 0; m < N_MEL; m++) v += s_melE[m] * s_dct[k][m];
      v *= 1.2f;                       // 缩放，让典型值落在 ±100 内
      int q = (int)lroundf(v);
      if (q > 127) q = 127;
      if (q < -127) q = -127;
      out[f * N_MFCC + k] = (int8_t)q;
    }
  }
  return frames;
}

// ---------------- 录音 ----------------
bool isRecording() { return s_recording; }

static void releasePcm() {
  if (s_pcm) { free(s_pcm); s_pcm = nullptr; }
}

int recordAndExtract(int8_t* out) {
  if (!s_ready || !out) return 0;
  s_lastRms = 0;

  // 录音缓冲按需分配、用完即还：避免常驻 25.6KB 把音乐的内存挤掉
  if (!s_pcm) {
    s_pcm = (int16_t*)malloc(REC_N * sizeof(int16_t));
    if (!s_pcm) { Serial.println("[KWS] malloc fail"); return 0; }
  }

  M5.Speaker.end();
  M5.Mic.end();
  delay(20);

  auto mc = M5.Mic.config();
  mc.sample_rate = SR;
  mc.stereo = false;
  mc.over_sampling = 1;
  mc.dma_buf_count = 8;
  mc.dma_buf_len = 256;
  M5.Mic.config(mc);

  if (!M5.Mic.begin()) {
    M5.Speaker.begin();
    return 0;
  }

  // ES8311 上电后约 1 秒内样本可能全 0：先等 400ms，再丢掉前 100ms
  delay(400);
  const int BLK = 320;
  int warm = 0;
  while (warm < SR / 10) {
    if (!M5.Mic.record(s_pcm, BLK, SR)) break;
    while (M5.Mic.isRecording()) delay(1);
    warm += BLK;
  }

  s_recording = true;
  int got = 0;
  while (got + BLK <= REC_N) {
    if (!M5.Mic.record(s_pcm + got, BLK, SR)) break;
    while (M5.Mic.isRecording()) delay(1);
    got += BLK;
  }
  s_recording = false;

  M5.Mic.end();
  M5.Speaker.begin();

  if (got < FRAME * 2) { releasePcm(); return 0; }

  // 统计 RMS：全静音时直接判失败，不再生成垃圾模板
  double sq = 0;
  for (int i = 0; i < got; i++) sq += (double)s_pcm[i] * (double)s_pcm[i];
  s_lastRms = (int)sqrt(sq / (double)got);
  if (s_lastRms < 25) { releasePcm(); return -1; }

  int frames = mfccFromPcm(s_pcm, got, out);
  releasePcm();
  return frames;
}

int lastRms() { return s_lastRms; }

// ---------------- DTW ----------------
// 带宽约束的 DTW，返回"每帧每维平均绝对差"
#define DTW_INF 0x3FFFFFFF

static int16_t s_cost[MAX_FR + 1];
static int16_t s_prev[MAX_FR + 1];

int dtwDistance(const int8_t* a, int na, const int8_t* b, int nb) {
  if (!a || !b || na <= 0 || nb <= 0) return DTW_INF;

  // 长度差超过 2 倍直接判不相关，省算力
  if (na * 2 < nb || nb * 2 < na) return DTW_INF;

  const int INF = 32000;
  for (int j = 0; j <= nb; j++) s_prev[j] = INF;

  // 带宽：允许 ±30% 的对齐偏移
  int band = (na > nb ? na : nb) / 3 + 2;
  if (band < 6) band = 6;

  for (int i = 1; i <= na; i++) {
    for (int j = 0; j <= nb; j++) s_cost[j] = INF;

    int jc = (int)((long)i * nb / na);          // 期望对齐点
    int j0 = jc - band; if (j0 < 1) j0 = 1;
    int j1 = jc + band; if (j1 > nb) j1 = nb;

    for (int j = j0; j <= j1; j++) {
      // L1 距离（13 维）
      const int8_t* pa = a + (i - 1) * N_MFCC;
      const int8_t* pb = b + (j - 1) * N_MFCC;
      int d = 0;
      for (int k = 0; k < N_MFCC; k++) {
        int t = (int)pa[k] - (int)pb[k];
        d += (t < 0 ? -t : t);
      }

      int best;
      if (i == 1 && j == 1) {
        best = 0;
      } else {
        best = s_prev[j];                       // 上
        if (j > 1 && s_prev[j - 1] < best) best = s_prev[j - 1];  // 左上
        if (s_cost[j - 1] < best) best = s_cost[j - 1];           // 左
      }
      int v = d + best;
      s_cost[j] = (v > INF) ? INF : (int16_t)v;
    }

    for (int j = 0; j <= nb; j++) s_prev[j] = s_cost[j];
  }

  int total = s_prev[nb];
  if (total >= INF) return DTW_INF;

  // 归一化：路径长度近似 (na+nb)，再除以 13 维
  int norm = (na + nb) * N_MFCC;
  return total * 10 / norm;      // ×10 保留一位小数，阈值也按这个尺度
}

}  // namespace KWS
