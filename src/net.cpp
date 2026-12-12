#include "net.h"
#include <esp_wifi.h>
#include "config.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <time.h>

namespace Net {

static Preferences s_pref;
static String s_ssid, s_pass;

#define NET_MAX 5

static void writeList(const String* ss, const String* pw, int n) {
  s_pref.begin("wifi", false);
  s_pref.putUChar("n", (uint8_t)n);
  for (int i = 0; i < n; i++) {
    char k[8];
    snprintf(k, sizeof(k), "s%d", i); s_pref.putString(k, ss[i]);
    snprintf(k, sizeof(k), "p%d", i); s_pref.putString(k, pw[i]);
  }
  s_pref.end();
}

static int readList(String* ss, String* pw) {
  s_pref.begin("wifi", true);
  int n = s_pref.getUChar("n", 0);
  if (n > NET_MAX) n = NET_MAX;
  for (int i = 0; i < n; i++) {
    char k[8];
    snprintf(k, sizeof(k), "s%d", i); ss[i] = s_pref.getString(k, "");
    snprintf(k, sizeof(k), "p%d", i); pw[i] = s_pref.getString(k, "");
  }
  // 兼容旧版单条记录
  if (n == 0) {
    String a = s_pref.getString("ssid", "");
    String b = s_pref.getString("pass", "");
    if (a.length()) { ss[0] = a; pw[0] = b; n = 1; }
  }
  s_pref.end();
  return n;
}

void save(const char* ssid, const char* pass) {
  String ss[NET_MAX], pw[NET_MAX];
  int n = readList(ss, pw);
  // 已存在则移到最前，否则插入最前
  int found = -1;
  for (int i = 0; i < n; i++) if (ss[i] == ssid) { found = i; break; }
  int m = 0;
  String ns[NET_MAX], np[NET_MAX];
  ns[m] = ssid; np[m] = pass; m++;
  for (int i = 0; i < n && m < NET_MAX; i++) {
    if (i == found) continue;
    ns[m] = ss[i]; np[m] = pw[i]; m++;
  }
  writeList(ns, np, m);
  s_ssid = ssid;
  s_pass = pass;
}

void begin() {
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  esp_wifi_set_ps(WIFI_PS_NONE);
  String ss[NET_MAX], pw[NET_MAX];
  int n = readList(ss, pw);
  if (n == 0) return;

  // 依次尝试已存网络（最多 3 个，每个最多 6 秒），连上即停
  int tries = n < 3 ? n : 3;
  for (int i = 0; i < tries; i++) {
    if (!ss[i].length()) continue;
    WiFi.begin(ss[i].c_str(), pw[i].c_str());
    uint32_t t0 = millis();
    while (millis() - t0 < 6000) {
      if (WiFi.status() == WL_CONNECTED) {
        s_ssid = ss[i]; s_pass = pw[i];
        return;
      }
      delay(100);
    }
    WiFi.disconnect();
    delay(200);
  }
}

void forget() {
  s_pref.begin("wifi", false);
  s_pref.clear();
  s_pref.end();
  s_ssid = "";
  s_pass = "";
  WiFi.disconnect(true);
}

String savedSsid() { return s_ssid; }
bool online() { return WiFi.status() == WL_CONNECTED; }

int scan(String* out, int maxN) {
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  int n = WiFi.scanNetworks();
  int k = 0;
  for (int i = 0; i < n && k < maxN; i++) {
    String s = WiFi.SSID(i);
    if (s.length() == 0) continue;
    out[k] = s;
    k++;
  }
  WiFi.scanDelete();
  return k;
}

bool connect(const char* ssid, const char* pass) {
  WiFi.begin(ssid, pass);
  uint32_t t0 = millis();
  while (millis() - t0 < WIFI_TIMEOUT_MS) {
    if (WiFi.status() == WL_CONNECTED) {
      save(ssid, pass);
      return true;
    }
    delay(200);
  }
  return false;
}

bool syncTime() {
  if (!online()) return false;
  configTime(8 * 3600, 0, NTP_SERVER, "ntp2.aliyun.com");
  struct tm tmv;
  for (int i = 0; i < 30; i++) {
    if (getLocalTime(&tmv, 500)) return true;
    delay(300);
  }
  return false;
}

String get(const char* url, int timeoutMs) {
  if (!online()) return String();
  HTTPClient http;
  http.setConnectTimeout(timeoutMs);
  http.setTimeout(timeoutMs);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  if (!http.begin(url)) return String();
  int code = http.GET();
  String body;
  if (code == 200) body = http.getString();
  http.end();
  return body;
}

}  // namespace Net
