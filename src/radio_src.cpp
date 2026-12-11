#include "radio_src.h"

static String parseHost(const String& url, uint16_t* port, String* path) {
  String u = url;
  int scheme = u.indexOf("://");
  if (scheme >= 0) u = u.substring(scheme + 3);
  int slash = u.indexOf('/');
  String hostPort = (slash < 0) ? u : u.substring(0, slash);
  *path = (slash < 0) ? "/" : u.substring(slash);
  int colon = hostPort.indexOf(':');
  if (colon >= 0) {
    *port = (uint16_t)hostPort.substring(colon + 1).toInt();
    return hostPort.substring(0, colon);
  }
  *port = 80;
  return hostPort;
}

bool RadioSrc::openUrl(const char* url) {
  uint16_t port = 80;
  String path;
  String host = parseHost(String(url), &port, &path);
  if (!connectHost(host, port, path)) return false;
  fillRing(8000);            // 先攒一缓冲再开播，避免开头就饿
  return true;
}

bool RadioSrc::connectHost(const String& host, uint16_t port, const String& path) {
  cli_.stop();
  if (!cli_.connect(host.c_str(), port, 8000)) return false;
  cli_.print(String("GET ") + path + " HTTP/1.1\r\n");
  cli_.print(String("Host: ") + host + "\r\n");
  cli_.print("User-Agent: ESP32ADV/1.0\r\n");
  cli_.print("Accept: */*\r\n");
  cli_.print("Icy-MetaData: 1\r\n");
  cli_.print("Connection: keep-alive\r\n\r\n");
  if (!readHeaders()) { cli_.stop(); return false; }
  chunkLeft_ = 0;
  metaLeft_  = 0;
  sinceMeta_ = 0;
  rd_ = wr_ = 0;
  total_ = secBytes_ = lastBps_ = 0;
  tLog_ = millis();
  return true;
}

bool RadioSrc::readHeaders() {
  uint32_t t0 = millis();
  String line;
  while (millis() - t0 < 8000) {
    if (!cli_.available()) { delay(2); continue; }
    int c = cli_.read();
    if (c < 0) continue;
    if (c == '\n') {
      line.trim();
      if (!line.length()) return true;
      String low = line;
      low.toLowerCase();
      if (low.startsWith("icy-metaint:")) metaint_ = line.substring(12).toInt();
      if (low.startsWith("transfer-encoding:") && low.indexOf("chunked") > 0) chunked_ = true;
      line = "";
    } else if (c != '\r') {
      line += (char)c;
    }
  }
  return false;
}

bool RadioSrc::readChunkSize() {
  String sz;
  uint32_t t0 = millis();
  while (millis() - t0 < 5000) {
    if (!cli_.available()) { delay(1); continue; }
    int c = cli_.read();
    if (c < 0) break;
    if (c == '\n') {
      sz.trim();
      if (!sz.length()) continue;                 // 块尾的 CRLF
      int semi = sz.indexOf(';');
      if (semi > 0) sz = sz.substring(0, semi);
      chunkLeft_ = (int)strtol(sz.c_str(), nullptr, 16);
      return chunkLeft_ > 0;
    }
    if (c != '\r') sz += (char)c;
  }
  return false;
}

// 取净荷：最多 max 字节，去掉 chunk 头和 ICY 元数据
int RadioSrc::pull(uint8_t* dst, uint32_t max, uint32_t waitMs) {
  uint32_t got = 0, t0 = millis();
  while (got < max) {
    if (chunked_ && chunkLeft_ <= 0) {
      if (!readChunkSize()) break;
      continue;
    }
    int avail = cli_.available();
    if (!avail) {
      if (millis() - t0 > waitMs) break;
      if (!cli_.connected() && millis() - t0 > 1500) break;
      delay(1);
      continue;
    }
    if (metaLeft_ > 0) {                          // 跳过元数据
      uint32_t n = (metaLeft_ > avail) ? avail : metaLeft_;
      if (chunked_ && (int)n > chunkLeft_) n = chunkLeft_;
      if (n > 512) n = 512;
      uint8_t tmp[512];
      int r = cli_.read(tmp, n);
      if (r > 0) { metaLeft_ -= r; if (chunked_) chunkLeft_ -= r; }
      continue;
    }
    uint32_t want = max - got;
    if (want > (uint32_t)avail) want = avail;
    if (chunked_ && want > (uint32_t)chunkLeft_) want = chunkLeft_;
    if (metaint_ > 0 && (int)want > metaint_ - sinceMeta_) want = metaint_ - sinceMeta_;
    int r = cli_.read(dst + got, want);
    if (r > 0) {
      got += r;
      if (chunked_) chunkLeft_ -= r;
      sinceMeta_ += r;
      if (metaint_ > 0 && sinceMeta_ >= metaint_) {
        if (chunked_ && chunkLeft_ <= 0) { if (!readChunkSize()) break; }
        uint32_t tw = millis();
        while (!cli_.available() && millis() - tw < 1500) delay(1);
        int l = cli_.available() ? cli_.read() : 0;
        if (l < 0) l = 0;
        metaLeft_  = l * 16;
        sinceMeta_ = 0;
        if (chunked_) chunkLeft_ -= 1;
      }
    }
  }
  return (int)got;
}

void RadioSrc::fillRing(uint32_t waitMs) {
  uint32_t t0 = millis();
  while (millis() - t0 < waitMs) {
    int space = RING - 1 - ((wr_ - rd_ + RING) % RING);
    if (space < 256) break;
    uint8_t tmp[1024];
    int want = space > (int)sizeof(tmp) ? sizeof(tmp) : space;
    int n = pull(tmp, want, 150);
    if (n <= 0) continue;                        // 继续等到超时
    for (int i = 0; i < n; i++) { ring_[wr_] = tmp[i]; wr_ = (wr_ + 1) % RING; }
    total_ += n; secBytes_ += n;
  }
  if (millis() - tLog_ > 1500) {
    lastBps_ = secBytes_; secBytes_ = 0; tLog_ = millis();
  }
}

uint32_t RadioSrc::read(void* data, uint32_t len) {
  calls_++;
  uint8_t* p = (uint8_t*)data;
  uint32_t out = 0;
  while (out < len) {
    if (rd_ == wr_) {
      fillRing(1500);                            // 缓冲空了，去网络补
      if (rd_ == wr_) break;
    }
    while (out < len && rd_ != wr_) {
      p[out++] = ring_[rd_];
      rd_ = (rd_ + 1) % RING;
    }
  }
  if (out == 0) zeroReads_++;
  if (millis() - tLog_ > 1500) {
    lastBps_ = secBytes_; secBytes_ = 0; tLog_ = millis();
  }
  return out;
}
