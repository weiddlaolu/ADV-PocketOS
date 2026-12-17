// ============ ADV PocketOS 全局配置 ============
#define FW_VERSION "v1.7.2"
// 只改这一个文件就能适配你的板子差异
#pragma once
#include <Arduino.h>

// ---------- SD 卡（与 CC1101/nRF 共用 SPI，务必一致）----------
#define PIN_SD_CS    12
#define PIN_SD_SCK   40
#define PIN_SD_MISO  39
#define PIN_SD_MOSI  14
#define SD_FREQ      40000000UL   // 40MHz；失败时 main 会回退到 20MHz

// ---------- 红外 ----------
#define PIN_IR_TX    44      // 官方 IR_TX_PIN=44；ADV 只有一颗红外"发射管"，无接收头
// #define PIN_IR_RX  -1     // 已移除：ADV 没有红外接收电路，无法自己学习遥控器
//                       学习功能需外接一体化接收头（如 1838），接 EXT 的 G1/G2 + 3V3 + GND

// ---------- 音频 ----------
#define AUDIO_VOLUME 70      // 0~255
#define KEY_SOUND    1       // 1=开按键音

// ---------- 键盘方向键码 ----------
// Cardputer 的箭头键在部分固件里报 0xB4~0xB7，兼容字母兜底
#define KEYCODE_LEFT   0xB4
#define KEYCODE_RIGHT  0xB5
#define KEYCODE_UP     0xB6
#define KEYCODE_DOWN   0xB7
#define CHAR_LEFT   'a'
#define CHAR_RIGHT  'd'
#define CHAR_UP     'w'
#define CHAR_DOWN   's'

// ---------- 网络 ----------
#define WIFI_TIMEOUT_MS   12000
#define NTP_SERVER        "ntp.aliyun.com"

// ---------- 聊天（MQTT，无需自建服务器）----------
#define MQTT_HOST     "broker.emqx.io"   // hivemq 在国内被 DNS 污染，换 EMQX 公共服务器
#define MQTT_PORT     1883
#define MQTT_TOPIC    "advpocketos/room1"
#define CHAT_MAX     40              // 本地保留消息条数

// ---------- 天气 ----------
#define WEATHER_HOST  "api.open-meteo.com"

// ---------- 界面 ----------
#define SCREEN_W 240
#define SCREEN_H 135
#define STAR_COUNT 70
#define UI_COL_BG     0x0000
#define UI_COL_FRAME  0xC618
#define UI_COL_TITLE  0x0010
#define UI_COL_SEL    0x0410
#define UI_COL_TEXT   0xFFFF
#define UI_COL_DIM    0x7BEF
#define UI_COL_ACCENT 0x07FF

#define MENU_PER_PAGE 3      // 一页显示 3 个图标，左右键翻页
