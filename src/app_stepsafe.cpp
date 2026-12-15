// ============================================================
// app_stepsafe.cpp —— 步安 StepSafe（计步 + 摔倒监测，纯本地）
// 平台：M5Stack Cardputer ADV / ESP32-S3FN8 / 8MB Flash / 无 PSRAM
// 框架：Arduino + PlatformIO (espressif32@6.9.0 / arduino-esp32 2.0.17)
// 依赖：M5Unified(IMU) + 本工程 UI:: / inputPoll() / Sound::
// 接口：namespace AppStepSafe { void enter(); bool loop(); }
// ------------------------------------------------------------
// IMU：M5Unified 自动探测（ADV 为 BMI270）
//   getAccel 单位 = g（1.0 ≈ 9.8 m/s²）
//   getGyro  单位 = °/s
// 算法：
//   计步   —— 加速度模长过阈值(1.15g) + 回落(1.02g) 双条件，250~1200ms 防抖
//   摔倒   —— 冲击(>2.2g) 冻结重力方向 → 2 秒后比对当前重力方向
//             夹角 > 60° 判定为疑似摔倒（不依赖设备安装方向）
// 全部本地运行，不联网、不发消息
// ============================================================
#include <Arduino.h>
#include <M5Unified.h>
#include "apps.h"
#include "ui.h"
#include "input.h"
#include "sound.h"

namespace AppStepSafe {

// ---------------- 可调参数 ----------------
static const uint32_t SAMPLE_MS   = 20;     // 采样周期 50Hz
static const uint32_t UI_MS       = 250;    // 界面刷新
static const uint32_t STEP_MIN_MS = 250;    // 相邻两步最小间隔
static const uint32_t STEP_MAX_MS = 1200;   // 超过则视为重新起步
static const float    STEP_HI     = 1.15f;  // 抬脚阈值(g)
static const float    STEP_LO     = 1.02f;  // 落地回落阈值(g)
static const float    IMPACT_G    = 2.20f;  // 冲击阈值(g)
static const float    FALL_ANGLE  = 60.0f;  // 姿态突变夹角(°)
static const uint32_t FALL_WAIT   = 2000;   // 冲击后观察窗口(ms)
static const float    STEP_LEN_M  = 0.70f;  // 步长(m)
static const float    KCAL_PER_STEP = 0.04f;
static const uint32_t GOAL        = 6000;   // 日目标步数

// ---------------- 状态 ----------------
static bool     s_ok = false;          // IMU 是否可用
static bool     s_paused = false;

static uint32_t s_steps = 0;
static uint32_t s_lastStepAt = 0;
static bool     s_armed = false;       // 是否已回落到低位，可以接下一次抬脚

static float    s_gx = 0, s_gy = 0, s_gz = 1;   // 低通后的重力方向
static float    s_fgx = 0, s_fgy = 0, s_fgz = 1; // 冲击瞬间冻结的重力方向

static bool     s_fallPending = false;
static uint32_t s_impactAt = 0;

static bool     s_alarm = false;
static uint32_t s_alarmAt = 0;
static uint32_t s_alarmCount = 0;

static uint8_t  s_eventCount = 0;
static char     s_eventTime[5][8];     // 最多记 5 次，格式 mm:ss

static float    s_sens = 1.0f;         // 0.8(迟钝) ~ 1.4(灵敏)
static uint32_t s_startAt = 0;
static uint32_t s_lastSample = 0;
static uint32_t s_lastUi = 0;
static uint32_t s_walkMs = 0;          // 处于"走动"的累计时间

// ---------------- 小工具 ----------------
static void fmtMMSS(uint32_t ms, char* out, size_t n) {
  uint32_t s = ms / 1000;
  snprintf(out, n, "%02u:%02u", (unsigned)(s / 60), (unsigned)(s % 60));
}

static float len3(float x, float y, float z) {
  return sqrtf(x * x + y * y + z * z);
}

static void sampleOnce() {
  float ax = 0, ay = 0, az = 1;
  if (!M5.Imu.getAccel(&ax, &ay, &az)) return;

  uint32_t now = millis();
  float a = len3(ax, ay, az);

  // ---- 重力方向低通（用于姿态对比）----
  const float k = 0.92f;
  s_gx = s_gx * k + ax * (1 - k);
  s_gy = s_gy * k + ay * (1 - k);
  s_gz = s_gz * k + az * (1 - k);

  if (s_paused || s_alarm) return;

  // ---- 计步 ----
  float hi = STEP_HI * s_sens;
  float lo = STEP_LO;
  if (a < lo) s_armed = true;

  if (s_armed && a > hi) {
    if (s_lastStepAt == 0 || (now - s_lastStepAt) >= STEP_MIN_MS) {
      if (s_lastStepAt == 0 || (now - s_lastStepAt) <= STEP_MAX_MS) {
        s_steps++;
        s_walkMs += (s_lastStepAt ? (now - s_lastStepAt) : 0);
      }
      s_lastStepAt = now;
      s_armed = false;
    }
  }

  // ---- 冲击检测 ----
  if (!s_fallPending && a > (IMPACT_G / s_sens)) {
    s_fallPending = true;
    s_impactAt = now;
    s_fgx = s_gx;
    s_fgy = s_gy;
    s_fgz = s_gz;
    return;
  }

  // ---- 冲击后比对姿态 ----
  if (s_fallPending && (now - s_impactAt) >= FALL_WAIT) {
    float dot = s_fgx * s_gx + s_fgy * s_gy + s_fgz * s_gz;
    float la = len3(s_fgx, s_fgy, s_fgz);
    float lb = len3(s_gx, s_gy, s_gz);
    float ang = 0;
    if (la > 0.001f && lb > 0.001f) {
      float c = dot / (la * lb);
      if (c > 1) c = 1;
      if (c < -1) c = -1;
      ang = acosf(c) * 57.29578f;
    }

    if (ang > FALL_ANGLE) {
      s_alarm = true;
      s_alarmAt = now;
      s_alarmCount++;
      if (s_eventCount < 5) {
        uint32_t run = now - s_startAt;
        fmtMMSS(run, s_eventTime[s_eventCount], sizeof(s_eventTime[0]));
        s_eventCount++;
      }
    }
    s_fallPending = false;
  }
}

// ---------------- 绘制 ----------------
static void drawMain() {
  UI::starfield(millis());
  UI::title("步安");

  char buf[48];

  // 步数
  snprintf(buf, sizeof(buf), "%lu", (unsigned long)s_steps);
  UI::t24(6, 20, buf, UI::C_YELLOW);

  snprintf(buf, sizeof(buf), "/ %lu 步", (unsigned long)GOAL);
  UI::t12(110, 30, buf, UI::C_DIM);

  // 进度条
  int w = 228, x = 6, y = 50, h = 8;
  UI::c().drawRect(x, y, w, h, UI::C_DGRAY);
  float p = (float)s_steps / (float)GOAL;
  if (p > 1) p = 1;
  int fill = (int)((w - 2) * p);
  if (fill > 0) UI::c().fillRect(x + 1, y + 1, fill, h - 2, p >= 1 ? UI::C_GREEN : UI::C_CYAN);

  // 距离 / 热量
  float km = s_steps * STEP_LEN_M / 1000.0f;
  float kcal = s_steps * KCAL_PER_STEP;
  snprintf(buf, sizeof(buf), "距离 %.2f km   热量 %d kcal", km, (int)kcal);
  UI::t12(6, 64, buf, UI::C_WHITE);

  // 状态
  const char* st = "静止";
  uint16_t stc = UI::C_DIM;
  uint32_t active = s_walkMs;
  float rate = (millis() - s_startAt) ? (float)active / (float)(millis() - s_startAt) : 0;
  if (s_paused)            { st = "已暂停"; stc = UI::C_GRAY; }
  else if (rate > 0.55f)   { st = "快走";   stc = UI::C_GREEN; }
  else if (rate > 0.20f)   { st = "慢走";   stc = UI::C_CYAN; }
  snprintf(buf, sizeof(buf), "状态 %s", st);
  UI::t12(6, 80, buf, stc);

  // 姿态角（相对水平面的倾斜）
  float la = len3(s_gx, s_gy, s_gz);
  int tilt = 0;
  if (la > 0.001f) {
    float c = s_gz / la;
    if (c > 1) c = 1;
    if (c < -1) c = -1;
    tilt = (int)(acosf(c) * 57.29578f);
  }
  snprintf(buf, sizeof(buf), "倾角 %d°   灵敏度 %.1f", tilt, s_sens);
  UI::t12(6, 96, buf, UI::C_TEAL);

  // 事件
  snprintf(buf, sizeof(buf), "异常记录 %u 次", (unsigned)s_eventCount);
  UI::t12(6, 110, buf, s_eventCount ? UI::C_RED : UI::C_DIM);

  if (!s_ok) UI::t16(6, 40, "IMU 不可用", UI::C_RED);

  snprintf(buf, sizeof(buf), "空格%s  R重置  %s",
           s_paused ? "继续" : "暂停", s_paused ? "已停" : "计步中");
  UI::statusBar(buf);
  UI::push();
}

static void drawAlarm() {
  UI::c().fillScreen(UI::C_RED);
  UI::title("警告");

  bool blink = ((millis() / 400) & 1);
  UI::t24(24, 34, "疑似摔倒！", blink ? UI::C_WHITE : UI::C_YELLOW);
  UI::t12(24, 66, "检测到姿态突变 + 冲击", UI::C_WHITE);

  char buf[40];
  snprintf(buf, sizeof(buf), "已记录 %lu 次", (unsigned long)s_alarmCount);
  UI::t12(24, 84, buf, UI::C_YELLOW);

  UI::t12(24, 104, "OK 解除   R 丢弃记录", UI::C_WHITE);
  UI::push();
}

// ---------------- 入口 ----------------
void enter() {
  s_ok = M5.Imu.isEnabled();
  if (!s_ok) {
    // 尝试显式启用（多数情况 M5.begin 已经带起来）
    M5.Imu.begin(&M5.In_I2C, M5.getBoard());
    s_ok = M5.Imu.isEnabled();
  }

  s_paused = false;
  s_steps = 0;
  s_lastStepAt = 0;
  s_armed = false;
  s_gx = 0; s_gy = 0; s_gz = 1;
  s_fallPending = false;
  s_alarm = false;
  s_alarmCount = 0;
  s_eventCount = 0;
  memset(s_eventTime, 0, sizeof(s_eventTime));
  s_startAt = millis();
  s_lastSample = 0;
  s_lastUi = 0;
  s_walkMs = 0;

  Serial.printf("[StepSafe] enter imu=%d heap=%u\n",
                (int)s_ok, (unsigned)ESP.getFreeHeap());

  drawMain();
}

bool loop() {
  uint32_t now = millis();

  // 采样节流
  if (s_ok && now - s_lastSample >= SAMPLE_MS) {
    s_lastSample = now;
    sampleOnce();
  }

  // 警报优先处理
  if (s_alarm) {
    if (now - s_alarmAt > 300) {
      s_alarmAt = now;
      Sound::err();
      drawAlarm();
    }
    KeyEvt e;
    if (inputPoll(e)) {
      if (e.ok) {
        s_alarm = false;
        s_lastUi = 0;
        drawMain();
        Sound::key();
        return true;
      }
      if (e.ch == 'r' || e.ch == 'R') {
        if (s_eventCount > 0) s_eventCount--;
        s_alarm = false;
        s_lastUi = 0;
        drawMain();
        Sound::key();
        return true;
      }
      if (e.back) {
        s_alarm = false;
        return false;
      }
    }
    return true;
  }

  // 常规刷新
  if (now - s_lastUi >= UI_MS) {
    s_lastUi = now;
    drawMain();
  }

  KeyEvt e;
  if (!inputPoll(e)) return true;

  if (e.back) {
    Serial.printf("[StepSafe] exit steps=%lu heap=%u\n",
                  (unsigned long)s_steps, (unsigned)ESP.getFreeHeap());
    return false;
  }

  if (e.up) {
    if (s_sens < 1.4f) s_sens += 0.1f;
    Sound::key(); drawMain(); return true;
  }
  if (e.down) {
    if (s_sens > 0.8f) s_sens -= 0.1f;
    Sound::key(); drawMain(); return true;
  }
  if (e.space) {
    s_paused = !s_paused;
    Sound::key(); drawMain(); return true;
  }
  if (e.ch == 'r' || e.ch == 'R') {
    s_steps = 0;
    s_walkMs = 0;
    s_lastStepAt = 0;
    s_startAt = millis();
    Sound::ok(); drawMain(); return true;
  }
  if (e.ok) {
    drawMain();
    return true;
  }
  return true;
}

}  // namespace AppStepSafe
