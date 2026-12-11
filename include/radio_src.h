#pragma once
#include <Arduino.h>
#include <WiFiClient.h>
#include <AudioFileSource.h>

// 网络流源：HTTP/1.1 chunked（服务器只对这种给全速）+ ICY 元数据剥离 + 32KB 预缓冲
class RadioSrc : public AudioFileSource {
 public:
  RadioSrc() {}
  ~RadioSrc() override { close(); }

  bool openUrl(const char* url);
  uint32_t read(void* data, uint32_t len) override;
  bool isOpen() override { return true; }
  uint32_t getSize() override { return 0; }
  uint32_t getPos() override { return total_; }
  bool close() override { cli_.stop(); return true; }
  bool seek(int32_t, int) override { return false; }

  uint32_t bps() const { return lastBps_; }
  int metaint() const { return metaint_; }
  uint32_t total() const { return total_; }
  uint32_t calls() const { return calls_; }
  uint32_t zeroReads() const { return zeroReads_; }
  bool chunked() const { return chunked_; }

 private:
  bool connectHost(const String& host, uint16_t port, const String& path);
  bool readHeaders();
  bool readChunkSize();
  int  pull(uint8_t* dst, uint32_t max, uint32_t waitMs);   // 取净荷字节（已去 chunk 头和 ICY）
  void fillRing(uint32_t waitMs);

  static const int RING = 32768;
  uint8_t  ring_[RING];
  int      rd_ = 0, wr_ = 0;

  WiFiClient cli_;
  bool     chunked_   = false;
  int      chunkLeft_ = 0;
  int      metaint_   = 0;
  int      metaLeft_  = 0;
  int      sinceMeta_ = 0;
  uint32_t total_     = 0;
  uint32_t secBytes_  = 0;
  uint32_t lastBps_   = 0;
  uint32_t tLog_      = 0;
  uint32_t calls_     = 0;
  uint32_t zeroReads_ = 0;
};
