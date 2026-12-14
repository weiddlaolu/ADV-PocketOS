// ============================================================
// voice.h —— ADV 语音消息模块（独立可复用）
// 目标平台：M5Stack Cardputer ADV / ESP32-S3FN8 / 8MB Flash / 无 PSRAM
// 框架：Arduino + PlatformIO (espressif32@6.9.0, arduino-esp32 2.0.17)
// 依赖：M5Unified、PubSubClient（仅发送时使用）；不依赖 ESP-SR / IDF 专有组件 / PSRAM
// ------------------------------------------------------------
// 【编码】
//   采集：16000 Hz / 单声道 / 16bit（ES8311 稳定档）
//   降采样：2:1 软件平均 → 8000 Hz（电话带宽，语音足够，省一半流量）★8kHz 编码
//   压缩：IMA ADPCM（DVI4），4bit/sample → 4000 字节/秒
//
// 【缓冲与时长】
//   发送缓冲：32000 字节（动态 malloc，首次录音时分配）
//   接收缓冲：32000 字节（动态 malloc，首次收到语音时分配）
//   最大录音时长：8000 ms（到点自动停止并发送）
//   每片 ADPCM 数据：1024 字节 ≈ 256 ms 音频；单条最多 32 片
//
// 【分片格式】（MQTT 二进制 payload，头部固定 13 字节）
//   偏移  长度  含义
//   0     1     'V'                魔数
//   1     1     0x01               协议版本
//   2     4     msgId (uint32 LE)  消息ID
//   6     1     seq                片号（0 基）
//   7     1     total              总片数（1~32）
//   8     2     len   (uint16 LE)  本片 ADPCM 字节数
//   10    2     crc   (uint16 LE)  本片数据的 CRC16-CCITT(FALSE)，初值 0xFFFF
//   12    1     nl                 昵称字节数（≤20）
//   13    nl    nick               昵称 UTF-8
//   13+nl len   data               ADPCM 数据
// ============================================================
#pragma once
#include <Arduino.h>

class PubSubClient;

// ---------- 用户要求的主体接口 ----------
void  voice_init(PubSubClient* mqtt, const char* topic, const char* nick);
bool  voice_start_record(void);                          // 开始录音；false=麦克风启动失败
int   voice_stop_and_send(void);                         // 停止并发送，返回时长(ms)，0=无内容
int   voice_on_chunk(const char* topic, const uint8_t* data, size_t len);
                                                         // 收到分片时调用；返回收齐后时长(ms)，0=未收齐
bool  voice_is_playing(void);
void  voice_loop(void);                                  // 主循环里必须高频轮询
  bool  voice_play_last(void);                             // 本地回放刚录的那条（验证麦克风用）

// ---------- UI 辅助接口（仅为界面显示，非必需）----------
bool        voice_is_recording(void);
int         voice_record_ms(void);                       // 当前录音已录时长
const char* voice_last_sender(void);                     // 最近一条完整语音的发送者
int         voice_take_sent_ms(void);                    // 取走"已发送"通知（含自动超时），取后清零
