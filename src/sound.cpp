#include "sound.h"
#include "config.h"
#include "audio_assets.h"
#include <M5Unified.h>

namespace Sound {
static uint8_t s_vol = AUDIO_VOLUME;
static bool    s_keyOn = true;

void setVolume(uint8_t v) {
  s_vol = v;
  M5.Speaker.setVolume(v);
}

void begin() {
  // 采样率对齐 44.1k，避免 M5.Speaker 内部重采样（重采样 = 发糊）
  auto sc = M5.Speaker.config();
  sc.sample_rate = 44100;
  M5.Speaker.config(sc);
  M5.Speaker.begin();
  M5.Speaker.setVolume(s_vol);
}

void bootJingle() {
  M5.Speaker.setVolume(s_vol);
  M5.Speaker.playWav(BOOT_WAV, BOOT_WAV_len);
}

void setKeyEnabled(bool on) { s_keyOn = on; }
bool keyEnabled() { return s_keyOn; }

void key() {
#if KEY_SOUND
  if (!s_keyOn) return;
  M5.Speaker.setVolume(s_vol);
  M5.Speaker.playWav(KEY_WAV, KEY_WAV_len, 1, -1, true);   // repeat=1：只响一次
#endif
}

void ok() {
  M5.Speaker.setVolume(s_vol);
  M5.Speaker.playWav(OK_WAV, OK_WAV_len, 1, -1, true);
}

void err() {
  M5.Speaker.setVolume(s_vol);
  M5.Speaker.playWav(ERR_WAV, ERR_WAV_len, 1, -1, true);
}

}  // namespace Sound
