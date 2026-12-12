#include "settings.h"
#include "config.h"
#include "sound.h"
#include <Preferences.h>
#include <M5Unified.h>

namespace Settings {

static Preferences s_p;
static uint8_t  s_level = 8;      // 1~8
static uint16_t s_offSec = 0;     // 0=不息屏
static bool     s_keySnd = true;
static uint8_t  s_vol = AUDIO_VOLUME;
static String   s_nick;
static uint8_t  s_chan = 1;
static bool     s_loaded = false;

static const uint16_t OFF_STEPS[] = {0, 10, 15, 30, 60};
static const int      OFF_N = 5;

void begin() {
  if (s_loaded) return;
  s_p.begin("cfg", false);
  s_level  = s_p.getUChar("lvl", 8);
  s_offSec = s_p.getUShort("off", 0);
  s_keySnd = s_p.getBool("ksnd", (KEY_SOUND != 0));
  s_vol    = s_p.getUChar("vol", AUDIO_VOLUME);
  s_nick   = s_p.getString("nick", "");
  s_chan   = s_p.getUChar("chan", 1);
  if (s_chan < 1) s_chan = 1;
  if (s_chan > 8) s_chan = 8;
  if (s_level < 1) s_level = 1;
  if (s_level > 8) s_level = 8;
  s_loaded = true;
}

int brightValue() { return (int)s_level * 255 / 8; }

void apply() {
  M5.Display.setBrightness(brightValue());
  Sound::setKeyEnabled(s_keySnd);
  Sound::setVolume(s_vol);
}

void setLevel(uint8_t v) {
  if (v < 1) v = 1;
  if (v > 8) v = 8;
  s_level = v;
  M5.Display.setBrightness(brightValue());
  if (s_loaded) s_p.putUChar("lvl", s_level);
}

uint8_t  level()  { return s_level; }
uint16_t offSec() { return s_offSec; }
bool     keySound() { return s_keySnd; }

void setOffSec(uint16_t s) {
  // 对齐到预设档位
  uint16_t best = OFF_STEPS[0];
  for (int i = 0; i < OFF_N; i++) if (s >= OFF_STEPS[i]) best = OFF_STEPS[i];
  s_offSec = best;
  if (s_loaded) s_p.putUShort("off", s_offSec);
}

void setKeySound(bool on) {
  s_keySnd = on;
  Sound::setKeyEnabled(on);
  if (s_loaded) s_p.putBool("ksnd", s_keySnd);
}

void setVolume(uint8_t v) {
  s_vol = v;
  Sound::setVolume(v);
  if (s_loaded) s_p.putUChar("vol", v);
}
uint8_t volume() { return s_vol; }

String nick() { return s_nick; }
void setNick(const String& n) {
  s_nick = n;
  if (s_loaded) s_p.putString("nick", s_nick);
}

uint8_t channel() { return s_chan; }
void setChannel(uint8_t c) {
  if (c < 1) c = 1;
  if (c > 8) c = 8;
  s_chan = c;
  if (s_loaded) s_p.putUChar("chan", c);
}

const char* version() { return FW_VERSION; }

}  // namespace Settings
