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

void save(const char* ssid, const char* pass) {
  s_pref.begin("wifi", false);
  s_pref.putString("ssid", ssid);
  s_pref.putString("pass", pass);
  s_pref.end();
  s_ssid = ssid;
  s_pass = pass;
}

void begin() {
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  esp_wifi_set_ps(WIFI_PS_NONE);
  s_pref.begin("wifi", true);
  s_ssid = s_pref.getString("ssid", "");
  s_pass = s_pref.getString("pass", "");
  s_pref.end();
  if (s_ssid.length()) {
    WiFi.begin(s_ssid.c_str(), s_pass.c_str());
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
