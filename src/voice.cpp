// ============================================================
// voice.cpp —— ADV 语音消息模块实现（IMA ADPCM / 8kHz / MQTT 分片）
// 说明见 voice.h 头部注释
// ============================================================
#include "voice.h"
#include <M5Unified.h>
#include <PubSubClient.h>
#include <esp_system.h>
#include "config.h"

// ---------------- 参数 ----------------
#define V_SR_IN       16000        // 采集采样率
#define V_SR_ENC      8000         // 编码采样率（降采样 2:1 后）
#define V_MAX_MS      8000         // 单条最长录音
#define V_MAX_BYTES   ((V_SR_ENC / 2) * (V_MAX_MS / 1000))   // 32000 字节
#define V_PKT_DATA    1024         // 每片 ADPCM 字节数
#define V_MAX_PKTS    32           // 最多片数（受 uint32 位图限制）
#define V_BLK_SAMPLES 256          // 每次采集 256 个样本 @16k = 16ms
#define V_HDR         13           // 分片头长度
#define V_MAX_NICK    20

// ---------------- 内部状态 ----------------
static PubSubClient* s_mqtt    = nullptr;
static const char*   s_topic   = nullptr;
static char          s_nick[V_MAX_NICK + 1] = {0};

static uint8_t* s_tx = nullptr;        // 32000 B
static size_t   s_txLen = 0;
static uint8_t* s_rx = nullptr;        // 32000 B
static bool     s_playLocal = false;    // 正在回放刚录的那条
static int      s_localLen  = 0;

static bool     s_recording = false;
static uint32_t s_recStart  = 0;
static int      s_sentNotify = 0;      // 自动超时发送的时长通知
static int      s_recInit   = 0;       // 跳过开头若干块
static bool     s_nibHi     = false;   // 半字节拼接状态
static uint8_t  s_nibVal    = 0;

static bool     s_playing = false;
static size_t   s_playOff = 0;
static uint8_t  s_playCh  = 0;
static int      s_rxLen   = 0;

// 接收重组
static uint32_t s_rxMsgId = 0;
static uint8_t  s_rxTotal = 0;
static uint32_t s_rxMask  = 0;
static uint32_t s_rxTick  = 0;
static char     s_rxFrom[V_MAX_NICK + 1] = {0};

// ---------------- IMA ADPCM 表 ----------------
static const int8_t kIdxTab[16] = { -1, -1, -1, -1, 2, 4, 6, 8,
                                    -1, -1, -1, -1, 2, 4, 6, 8 };
static const int16_t kStepTab[89] = {
  7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31,
  34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143,
  157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658,
  724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024,
  3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899,
  15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767
};

static int32_t s_encIdx = 0, s_encPred = 0;
static int32_t s_decIdx = 0, s_decPred = 0;

static uint8_t adpcmEnc(int16_t sample) {
  int step = kStepTab[s_encIdx];
  int diff = (int)sample - s_encPred;
  uint8_t code = 0;
  if (diff < 0) { code = 8; diff = -diff; }
  int delta = step >> 3;
  if (diff >= step)        { code |= 4; diff -= step;        delta += step; }
  if (diff >= (step >> 1)) { code |= 2; diff -= (step >> 1); delta += (step >> 1); }
  if (diff >= (step >> 2)) { code |= 1; delta += (step >> 2); }
  if (code & 8) s_encPred -= delta; else s_encPred += delta;
  if (s_encPred > 32767)  s_encPred = 32767;
  if (s_encPred < -32768) s_encPred = -32768;
  s_encIdx += kIdxTab[code];
  if (s_encIdx < 0)  s_encIdx = 0;
  if (s_encIdx > 88) s_encIdx = 88;
  return (uint8_t)(code & 0x0F);
}

static int16_t adpcmDec(uint8_t code) {
  int step = kStepTab[s_decIdx];
  int delta = step >> 3;
  if (code & 4) delta += step;
  if (code & 2) delta += (step >> 1);
  if (code & 1) delta += (step >> 2);
  if (code & 8) s_decPred -= delta; else s_decPred += delta;
  if (s_decPred > 32767)  s_decPred = 32767;
  if (s_decPred < -32768) s_decPred = -32768;
  s_decIdx += kIdxTab[code];
  if (s_decIdx < 0)  s_decIdx = 0;
  if (s_decIdx > 88) s_decIdx = 88;
  return (int16_t)s_decPred;
}

// ---------------- CRC16-CCITT (FALSE) ----------------
static uint16_t crc16(const uint8_t* d, size_t n) {
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < n; i++) {
    crc ^= (uint16_t)d[i] << 8;
    for (int b = 0; b < 8; b++)
      crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
  }
  return crc;
}

static int msOfBytes(size_t bytes) {
  return (int)((uint32_t)bytes * 2 * 1000 / V_SR_ENC);
}

// ---------------- 发送 ----------------
static bool sendAll() {
  if (!s_mqtt || !s_mqtt->connected() || s_txLen == 0) return false;
  uint8_t total = (uint8_t)((s_txLen + V_PKT_DATA - 1) / V_PKT_DATA);
  if (total == 0 || total > V_MAX_PKTS) return false;

  uint32_t msgId = esp_random();
  uint8_t  nl = (uint8_t)strlen(s_nick);
  if (nl > V_MAX_NICK) nl = V_MAX_NICK;

  static uint8_t pkt[V_HDR + V_MAX_NICK + V_PKT_DATA];
  for (uint8_t seq = 0; seq < total; seq++) {
    size_t off = (size_t)seq * V_PKT_DATA;
    size_t n = s_txLen - off;
    if (n > V_PKT_DATA) n = V_PKT_DATA;

    size_t p = 0;
    pkt[p++] = 'V';
    pkt[p++] = 0x01;
    pkt[p++] = (uint8_t)(msgId & 0xFF);
    pkt[p++] = (uint8_t)((msgId >> 8) & 0xFF);
    pkt[p++] = (uint8_t)((msgId >> 16) & 0xFF);
    pkt[p++] = (uint8_t)((msgId >> 24) & 0xFF);
    pkt[p++] = seq;
    pkt[p++] = total;
    pkt[p++] = (uint8_t)(n & 0xFF);
    pkt[p++] = (uint8_t)((n >> 8) & 0xFF);
    uint16_t crc = crc16(s_tx + off, n);
    pkt[p++] = (uint8_t)(crc & 0xFF);
    pkt[p++] = (uint8_t)((crc >> 8) & 0xFF);
    pkt[p++] = nl;
    memcpy(pkt + p, s_nick, nl); p += nl;
    memcpy(pkt + p, s_tx + off, n); p += n;

    if (!s_mqtt->publish(s_topic, pkt, p)) return false;
    s_mqtt->loop();
    delay(20);                    // 轻节流，避免公共 broker 限流
  }
  return true;
}

// ---------------- 结束录音 ----------------
static int finishRecord(bool doSend) {
  if (!s_recording) return 0;
  M5.Mic.end();
  s_recording = false;

  // ES8311 从 ADC 切回 DAC：必须 end()+begin() 才会重跑 enable 回调重新配置 codec，
  // 同时也把 I2S_NUM_1 的 BCLK/WS 引脚释放回来。
  M5.Speaker.end();
  M5.Speaker.begin();
  M5.Speaker.setVolume(AUDIO_VOLUME);

  int ms = msOfBytes(s_txLen);
  if (doSend) sendAll();
  else s_txLen = 0;
  return ms;
}

// ---------------- 对外接口 ----------------
void voice_init(PubSubClient* mqtt, const char* topic, const char* nick) {
  s_mqtt  = mqtt;
  s_topic = topic;
  memset(s_nick, 0, sizeof(s_nick));
  strncpy(s_nick, nick ? nick : "", V_MAX_NICK);
  s_recording = false;
  s_playing   = false;
  s_rxLen     = 0;
  s_rxMask    = 0;
  s_sentNotify = 0;
}

bool voice_start_record(void) {
  if (s_recording) return false;
  if (!s_tx) {
    s_tx = (uint8_t*)malloc(V_MAX_BYTES);
    if (!s_tx) return false;
  }
  M5.Speaker.stop();
  M5.Speaker.end();               // 释放 I2S_NUM_1 与 BCLK/WS 引脚，避免与麦克风抢引脚
  delay(20);

  auto mc = M5.Mic.config();
  mc.sample_rate   = V_SR_IN;
  mc.dma_buf_len   = 128;
  mc.dma_buf_count = 6;
  M5.Mic.config(mc);
  if (!M5.Mic.begin()) return false;
  delay(150);                     // ES8311 上电预热

  s_encIdx = 0; s_encPred = 0;
  s_txLen  = 0;
  s_recInit = 0;
  s_nibHi  = false;
  s_nibVal = 0;
  s_recStart = millis();
  s_recording = true;
  return true;
}

int voice_stop_and_send(void) {
  if (!s_recording) return 0;
  return finishRecord(true);
}

// 接收分片；返回收齐后的时长(ms)，0 表示未收齐
int voice_on_chunk(const char* topic, const uint8_t* d, size_t len) {
  (void)topic;
  if (len < V_HDR) return 0;
  if (d[0] != 'V' || d[1] != 0x01) return 0;

  uint32_t msgId = (uint32_t)d[2] | ((uint32_t)d[3] << 8) |
                   ((uint32_t)d[4] << 16) | ((uint32_t)d[5] << 24);
  uint8_t seq   = d[6];
  uint8_t total = d[7];
  uint16_t dlen = (uint16_t)d[8] | ((uint16_t)d[9] << 8);
  uint16_t crc  = (uint16_t)d[10] | ((uint16_t)d[11] << 8);
  uint8_t  nl   = d[12];

  if (total == 0 || total > V_MAX_PKTS || seq >= total) return 0;
  if (nl > V_MAX_NICK) return 0;
  if (V_HDR + (size_t)nl + dlen > len) return 0;
  if (dlen == 0) return 0;

  const uint8_t* ndata = d + V_HDR;
  const uint8_t* pdata = ndata + nl;
  if (crc16(pdata, dlen) != crc) return 0;          // 丢包/坏包直接丢弃

  char who[V_MAX_NICK + 1] = {0};
  memcpy(who, ndata, nl);

  if (!s_rx) {
    s_rx = (uint8_t*)malloc(V_MAX_BYTES);
    if (!s_rx) return 0;
  }

  bool reset = (msgId != s_rxMsgId) || (seq == 0) ||
               (millis() - s_rxTick > 15000);
  if (reset) {
    s_rxMsgId = msgId;
    s_rxTotal = total;
    s_rxMask  = 0;
    s_rxLen   = 0;
    strncpy(s_rxFrom, who, V_MAX_NICK);
    s_rxFrom[V_MAX_NICK] = 0;
  }
  s_rxTick = millis();

  size_t off = (size_t)seq * V_PKT_DATA;
  if (off + dlen > V_MAX_BYTES) return 0;
  memcpy(s_rx + off, pdata, dlen);
  if (seq == total - 1) s_rxLen = (int)(off + dlen);
  s_rxMask |= (1UL << seq);

  uint32_t all = (total >= 32) ? 0xFFFFFFFFUL : ((1UL << total) - 1UL);
  if ((s_rxMask & all) != all || s_rxLen <= 0) return 0;

  // 收齐 → 开始播放
  s_rxMask = 0;
  s_playLocal = false;
  s_playing = true;
  s_playOff = 0;
  s_playCh  = 0;
  s_decIdx  = 0;
  s_decPred = 0;
  return msOfBytes((size_t)s_rxLen);
}

bool voice_is_playing(void) { return s_playing; }

bool voice_play_last(void) {
  if (!s_tx || s_txLen <= 0) return false;
  if (s_playing) return false;
  s_localLen  = s_txLen;
  s_playLocal = true;
  s_playOff = 0; s_playCh = 0; s_decIdx = 0; s_decPred = 0;
  s_playing = true;
  return true;
}

void voice_loop(void) {
  // ---------- 录音：每次采一块 16ms，边录边压 ----------
  if (s_recording) {
    static int16_t blk[V_BLK_SAMPLES];

    if (voice_record_ms() >= V_MAX_MS) {
      int ms = finishRecord(true);       // 超时自动发送
      s_sentNotify = ms;
    } else if (s_txLen + 1 < V_MAX_BYTES) {
      if (!M5.Mic.record(blk, V_BLK_SAMPLES, V_SR_IN)) {
        finishRecord(false);
      } else {
        while (M5.Mic.isRecording()) delay(1);
        if (s_recInit < 3) {             // 丢掉开头 3 块启动噪声
          s_recInit++;
        } else {
          for (int i = 0; i + 1 < V_BLK_SAMPLES; i += 2) {
            int32_t s = ((int32_t)blk[i] + (int32_t)blk[i + 1]) / 2;   // 16k→8k
            uint8_t code = adpcmEnc((int16_t)s);
            if (!s_nibHi) { s_nibVal = code; s_nibHi = true; }
            else { s_tx[s_txLen++] = (uint8_t)(s_nibVal | (code << 4)); s_nibHi = false; }
          }
        }
      }
    } else {
      int ms = finishRecord(true);       // 缓冲满，自动发送
      s_sentNotify = ms;
    }
  }

  // ---------- 播放：单通道，等空闲再喂下一块（双通道并发会叠音 → 听起来像回声）----------
  if (s_playing) {
    static bool    s_volBoost = false;
    static uint8_t s_volOld   = 0;
    if (!s_volBoost) {
      s_volOld = M5.Speaker.getVolume();
      if (s_volOld < 200) M5.Speaker.setVolume(200);
      s_volBoost = true;
    }
    static int16_t pcm[2048 * 2];
    const uint8_t* src  = s_playLocal ? s_tx : s_rx;
    size_t         sLen = s_playLocal ? (size_t)s_localLen : (size_t)s_rxLen;

    if (!M5.Speaker.isPlaying(0)) {
      if (s_playOff < sLen) {
        size_t n = sLen - s_playOff;
        if (n > 2048) n = 2048;                // 512ms 一块，减少块间缝隙
        for (size_t i = 0; i < n; i++) {
          uint8_t b = src[s_playOff + i];
          int32_t a = (int32_t)adpcmDec(b & 0x0F) * 2;
          int32_t c = (int32_t)adpcmDec(b >> 4) * 2;
          if (a > 32000) a = 32000; if (a < -32000) a = -32000;
          if (c > 32000) c = 32000; if (c < -32000) c = -32000;
          pcm[i * 2]     = (int16_t)a;
          pcm[i * 2 + 1] = (int16_t)c;
        }
        if (M5.Speaker.playRaw(pcm, n * 2, V_SR_ENC, false, 1, 0, true)) s_playOff += n;
      } else {
        s_playing = false;
        s_playLocal = false;
        if (s_volBoost) { M5.Speaker.setVolume(s_volOld); s_volBoost = false; }
      }
    }
  }
}

bool voice_is_recording(void) { return s_recording; }

int voice_record_ms(void) {
  if (!s_recording) return 0;
  int ms = (int)(millis() - s_recStart);
  return ms > V_MAX_MS ? V_MAX_MS : ms;
}

const char* voice_last_sender(void) { return s_rxFrom; }

int voice_take_sent_ms(void) {
  int v = s_sentNotify;
  s_sentNotify = 0;
  return v;
}
