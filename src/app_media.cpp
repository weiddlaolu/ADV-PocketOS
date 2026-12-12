#include <M5Unified.h>
#include <SD.h>
#include "config.h"
#include "ui.h"
#include "input.h"
#include "sound.h"
#include "net.h"
#include "apps.h"

#include <AudioFileSourceSD.h>
#include <AudioFileSourceHTTPStream.h>
#include <AudioFileSourceBuffer.h>
#include <AudioFileSourceICYStream.h>
#include "radio_src.h"
#include <Audio.h>
#include <AudioGeneratorMP3.h>
#include <AudioOutput.h>

// ============ 把解码后的 PCM 喂给 M5.Speaker ============
// 3 缓冲 + 固定声道直送扬声器（build32 版本：音乐音质最好）
class AudioOutputM5 : public AudioOutput {
 public:
  AudioOutputM5() { hertz = 44100; }
  bool SetRate(int hz) override { hertz = hz; return true; }
  bool SetChannels(int ch) override { (void)ch; return true; }
  bool begin() override { pos_ = 0; idx_ = 0; return true; }
  bool ConsumeSample(int16_t sample[2]) override {
    buf_[idx_][pos_ * 2]     = sample[0];
    buf_[idx_][pos_ * 2 + 1] = sample[1];
    if (++pos_ >= BLK) {
      uint32_t t0 = millis();
      while (M5.Speaker.isPlaying(CH) >= 2 && (millis() - t0) < 40) { delay(1); }
      M5.Speaker.playRaw(buf_[idx_], BLK * 2, hertz, true, 1, CH, false);
      idx_ = (idx_ + 1) % 3;
      pos_ = 0;
    }
    return true;
  }
  bool stop() override { pos_ = 0; return true; }
 private:
  static const int BLK = 512;
  static const int CH  = 7;
  int16_t buf_[3][BLK * 2];
  int idx_ = 0, pos_ = 0;
};


static AudioOutputM5   s_out;
static AudioGeneratorMP3* s_mp3 = nullptr;
static AudioFileSource*   s_src = nullptr;
static AudioFileSource*   s_http = nullptr;   // 电台底层 HTTP（被 Buffer 包着）
static bool s_paused = false;

// ---------------- 统一解码任务（音乐/电台共用） ----------------
static volatile bool s_run = false;
static TaskHandle_t  s_dec = nullptr;


static void decodeTask(void*) {
  while (s_run) {
    if (!s_mp3 || !s_mp3->isRunning()) break;
    if (!s_mp3->loop()) break;
    taskYIELD();
  }
  s_run = false;
  s_dec = nullptr;
  vTaskDelete(nullptr);
}

static void audioStartDecode() {
  if (s_dec) return;
  s_run = true;
  disableCore0WDT();       // 网络卡住时解码任务会死在 read 里，关掉 core0 空闲看门狗，避免被强制重启
  xTaskCreatePinnedToCore(decodeTask, "dec", 16384, nullptr, 5, &s_dec, 0);
}

static void audioStopDecode() {
  s_run = false;
  for (int i = 0; i < 100 && s_dec; i++) vTaskDelay(pdMS_TO_TICKS(2));
  if (s_dec) { vTaskDelete(s_dec); s_dec = nullptr; }
}

static void audioStop() {
  audioStopDecode();
  if (s_mp3) { s_mp3->stop(); delete s_mp3; s_mp3 = nullptr; }
  if (s_src) { s_src->close(); delete s_src; s_src = nullptr; }
  if (s_http) { s_http->close(); delete s_http; s_http = nullptr; }
  // 不再调 M5.Speaker.stop()：队列里有数据时它会阻塞，导致按停止/退出像死机
  s_paused = false;
}



// ================= 后台预取源：连续读网络，不再"空了才填" =================
// ESP8266Audio 自带的 AudioFileSourceBuffer 是"读空了才去填满"，
// 128kbps 下填满 16KB 要 1 秒 → 表现就是「一秒一卡」。
// 这里改成独立任务持续往环形缓冲写，解码侧永远有货。
class PrefetchSrc : public AudioFileSource {
 public:
  PrefetchSrc(AudioFileSource* base, int bytes) : b_(base), cap_(bytes) {
    buf_ = (uint8_t*)malloc(bytes);
    wr_ = rd_ = 0; eof_ = false; run_ = false; t_ = nullptr;
  }
  ~PrefetchSrc() { stop(); free(buf_); }
  void start() {
    if (!buf_ || run_) return;
    run_ = true;
    xTaskCreatePinnedToCore(task, "pre", 4096, this, 4, &t_, 0);
  }
  void stop() {
    run_ = false;
    for (int i = 0; i < 100 && t_; i++) vTaskDelay(pdMS_TO_TICKS(2));
    if (t_) { vTaskDelete(t_); t_ = nullptr; }
  }
  uint32_t read(void* data, uint32_t len) override {
    uint8_t* p = (uint8_t*)data; uint32_t n = 0; uint32_t t0 = millis();
    while (n < len) {
      if (rd_ != wr_) { p[n++] = buf_[rd_]; rd_ = (rd_ + 1) % cap_; }
      else if (eof_) break;
      else if (millis() - t0 > 1500) break;      // 网络卡死也要返回，不锁死解码
      else vTaskDelay(1);
    }
    return n;
  }
  bool isOpen() override { return b_ && b_->isOpen(); }
  uint32_t getSize() override { return b_ ? b_->getSize() : 0; }
  uint32_t getPos() override { return b_ ? b_->getPos() : 0; }
  bool close() override { stop(); return b_ ? b_->close() : false; }
  bool seek(int32_t pos, int dir) override { return b_ ? b_->seek(pos, dir) : false; }
  uint32_t getFillLevel() const { int d = (int)wr_ - (int)rd_; return d >= 0 ? d : d + cap_; }
  uint32_t capacity() const { return cap_; }

 private:
  static void task(void* arg) {
    PrefetchSrc* self = (PrefetchSrc*)arg;
    uint8_t tmp[1024];
    while (self->run_) {
      int space = (int)self->cap_ - 1 - self->getFillLevel();
      if (self->eof_ || !self->b_) { vTaskDelay(pdMS_TO_TICKS(20)); continue; }
      if (space < 256) { vTaskDelay(pdMS_TO_TICKS(5)); continue; }
      uint32_t want = space > (int)sizeof(tmp) ? sizeof(tmp) : space;
      uint32_t got = self->b_->read(tmp, want);
      if (!got) { vTaskDelay(pdMS_TO_TICKS(5)); continue; }
      for (uint32_t i = 0; i < got; i++) {
        self->buf_[self->wr_] = tmp[i];
        self->wr_ = (self->wr_ + 1) % self->cap_;
      }
    }
    self->t_ = nullptr;
    vTaskDelete(nullptr);
  }

  AudioFileSource* b_;
  uint8_t* buf_;
  uint32_t cap_;
  volatile uint32_t wr_, rd_;
  volatile bool eof_, run_;
  TaskHandle_t t_;
};

// ================= 音乐（SD 卡 MP3）=================
namespace AppMusic {
static const int MAX_TRACKS = 80;
static String s_tracks[MAX_TRACKS];
static int s_n = 0, s_sel = 0, s_top = 0;
static int s_dbgAll = 0;          // 目录里一共多少个条目（调试用）
static String s_now;
static bool s_playing = false;

static void scanTracks() {
  s_n = 0;
  if (!sdReady()) return;
  File dir = SD.open("/music");
  if (!dir) return;
  while (s_n < MAX_TRACKS) {
    File f = dir.openNextFile();
    if (!f) break;
    String name = f.name();
    if (!f.isDirectory()) {
      String low = name;
      low.toLowerCase();
      if (low.endsWith(".mp3") || low.endsWith(".wav")) {
        int slash = name.lastIndexOf('/');
        if (slash >= 0) name = name.substring(slash + 1);
        s_tracks[s_n++] = name;
      }
    }
    f.close();
  }
  dir.close();
}

void play(int i) {
  audioStop();
  if (i < 0 || i >= s_n) return;
  String path = "/music/" + s_tracks[i];
  s_src = new AudioFileSourceSD(path.c_str());
  s_mp3 = new AudioGeneratorMP3();
  if (!s_mp3->begin(s_src, &s_out)) { audioStop(); Sound::err(); return; }
  s_now = s_tracks[i];
  s_playing = true;
  s_paused = false;
  audioStartDecode();
}

static void draw() {
  if (!UI::hasCanvas()) return;
  UI::starfield(millis());
  UI::title("音乐  ·  SD/music");
  if (!sdReady()) {
    UI::tCenter(52, "未检测到 SD 卡", UI::C_RED, 16);
    UI::statusBar("Opt 返回");
    UI::push();
    return;
  }
  if (s_n == 0) {
    UI::tCenter(48, "没有找到曲目", UI::C_YELLOW, 16);
    UI::tCenter(70, "请把 mp3 放到 SD:/music", UI::C_DIM, 12);
    UI::statusBar("Opt 返回");
    UI::push();
    return;
  }
  if (s_sel < s_top) s_top = s_sel;
  if (s_sel > s_top + 3) s_top = s_sel - 3;

  for (int r = 0; r < 4; r++) {
    int i = s_top + r;
    if (i >= s_n) break;
    int y = 22 + r * 17;
    bool cur = (i == s_sel);
    if (cur) UI::c().fillRect(2, y - 1, 236, 16, UI::C_TEAL);
    UI::t12(6, y, s_tracks[i].c_str(), cur ? UI::C_YELLOW : UI::C_WHITE);
    if (s_playing && s_now == s_tracks[i]) UI::t12(212, y, s_paused ? "‖" : "▶", UI::C_CYAN);
  }
  if (s_playing && s_src) {
    uint32_t sz = s_src->getSize();
    uint32_t p  = s_src->getPos();
    int pct = sz ? (int)((uint64_t)p * 100 / sz) : 0;
    if (pct > 100) pct = 100;
    UI::c().drawRoundRect(8, 100, SCREEN_W - 16, 8, 3, UI::C_DGRAY);
    if (pct > 0) UI::c().fillRoundRect(9, 101, (SCREEN_W - 18) * pct / 100, 6, 3, UI::C_CYAN);
  }
  char b[48];
  if (s_playing) snprintf(b, sizeof(b), "←→切歌 空格停 v%d", (int)M5.Speaker.getVolume());
  else           snprintf(b, sizeof(b), "%d/%d v%d h%dk  Enter播放", s_sel + 1, s_n,
                          (int)M5.Speaker.getVolume(), (int)(ESP.getFreeHeap()/1024));
  UI::statusBar(b);
  UI::push();
}

void enter() {
  scanTracks();
  s_sel = 0; s_top = 0;
  draw();
}

bool loop() {
  KeyEvt e;
  bool hasEvt = inputPoll(e);        // 先收键，再解码——否则播放时按键被拖住
  if (hasEvt) {
    if (e.back || e.ch == '`' || e.ch == 0x1B) { audioStop(); s_playing = false; UI::restore(); return false; }
    else if (s_playing && (e.left || e.ch == '[')) {          // 上一首
      s_sel = (s_sel + s_n - 1) % max(s_n, 1); play(s_sel); Sound::ok(); draw();
    }
    else if (s_playing && (e.right || e.ch == ']')) {         // 下一首
      s_sel = (s_sel + 1) % max(s_n, 1); play(s_sel); Sound::ok(); draw();
    }
    else if (e.up)   { s_sel = (s_sel + s_n - 1) % max(s_n, 1); Sound::key(); draw(); }
    else if (e.down) { s_sel = (s_sel + 1) % max(s_n, 1); Sound::key(); draw(); }
    else if (e.ok)   { play(s_sel); Sound::ok(); draw(); }
    else if (e.ch == 'x' || e.ch == 'X') {      // x = 停止播放（留在列表）
      audioStop(); s_playing = false; Sound::key(); draw();
    }
    else if (e.space) {                 // 空格 = 停止播放
      if (s_playing) { audioStop(); s_playing = false; s_paused = false; }
      Sound::key(); draw();
    } else if (!s_playing && (e.left || e.right || e.ch == ',' || e.ch == '/' ||
               e.ch == '[' || e.ch == ']' || e.ch == '-' || e.ch == '=')) {
      bool up = (e.right || e.ch == '/' || e.ch == ']' || e.ch == '=');
      int step = up ? 20 : -20;
      int v = max(0, min(255, (int)M5.Speaker.getVolume() + step));
      Sound::setVolume((uint8_t)v);
      Sound::key(); draw();
    }
  }
  if (!s_dec) vTaskDelay(1);          // 无解码任务时也让出 CPU
  return true;
}
}  // namespace AppMusic

// ================= 电台（网络 MP3 流）=================
