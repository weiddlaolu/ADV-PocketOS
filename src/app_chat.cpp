#include <M5Unified.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <SD.h>
#include "config.h"
#include "ui.h"
#include "input.h"
#include "pinyin.h"
#include "sound.h"
#include "net.h"
#include "apps.h"
#include "settings.h"
#include <M5Cardputer.h>
#include "voice.h"

namespace AppChat {

static WiFiClient s_wifiClient;
static PubSubClient s_mqtt(s_wifiClient);

static String s_msgs[CHAT_MAX];
static int s_n = 0;
static int s_scroll = 0;        // 0 = 最新在底部
static String s_input;
static String s_nick;
static String s_topic;
static String s_vtopic;
static bool   s_fnPrev = false;
static bool   s_altPrev = false;
static String s_status = "未连接";

// ---------- 在线状态（MQTT retain + 遗嘱 + 心跳）----------
#define PRESENCE_PREFIX "advpocketos/presence/"
#define PEER_MAX 8
struct Peer { String nick; uint32_t lastSeen; bool online; };
static Peer s_peers[PEER_MAX];
static int  s_peerN = 0;

static Peer* peerFind(const String& n) {
  for (int i = 0; i < s_peerN; i++) if (s_peers[i].nick == n) return &s_peers[i];
  return nullptr;
}
static void peerSet(const String& n, bool on) {
  Peer* p = peerFind(n);
  if (!p) {
    if (s_peerN < PEER_MAX) p = &s_peers[s_peerN++];
    else p = &s_peers[PEER_MAX - 1];
  }
  p->nick = n; p->online = on; p->lastSeen = millis();
}
static int onlineCount() {
  int c = 0;
  for (int i = 0; i < s_peerN; i++) if (s_peers[i].online) c++;
  return c;
}
static void peerTick() {
  uint32_t now = millis();
  for (int i = 0; i < s_peerN; i++)
    if (s_peers[i].online && now - s_peers[i].lastSeen > 70000) s_peers[i].online = false;
}
static void draw();
static bool s_typing = false;

// ---- 迷你拼音输入法状态 ----
static bool s_pyMode = false;
static char s_py[16] = {0};
static int  s_pyLen = 0;
static PinyinResult s_cand;
static int  s_page = 0;

// 删除末尾一个完整 UTF-8 字符（中文占 3 字节，不能按字节删）
static void utf8Pop(String& str) {
  int len = str.length();
  if (!len) return;
  int i = len - 1;
  int back = 1;
  while (i > 0 && ((uint8_t)str[i] & 0xC0) == 0x80 && back < 4) { i--; back++; }
  str.remove(len - back);
}

static void trimMsgs() {
  if (s_n > CHAT_MAX) {
    for (int i = 1; i < s_n; i++) s_msgs[i - 1] = s_msgs[i];
    s_n = CHAT_MAX;
  }
}

// ---------- 聊天历史（落盘到 SD）----------
#define CHAT_HIST "/chat/history.txt"
static void histAppend(const String& line) {
  if (!sdReady()) return;
  if (!SD.exists("/chat")) SD.mkdir("/chat");
  File f = SD.open(CHAT_HIST, FILE_APPEND);
  if (f) { f.println(line); f.close(); }
}

static void histLoad() {
  if (!sdReady() || !SD.exists(CHAT_HIST)) return;
  File f = SD.open(CHAT_HIST);
  if (!f) return;
  String tmp[CHAT_MAX];
  int n = 0;
  while (f.available()) {
    String l = f.readStringUntil(0x0A);
    l.trim();
    if (!l.length()) continue;
    if (n < CHAT_MAX) tmp[n++] = l;
    else { for (int i = 1; i < CHAT_MAX; i++) tmp[i - 1] = tmp[i]; tmp[CHAT_MAX - 1] = l; }
  }
  f.close();
  for (int i = 0; i < n; i++) s_msgs[i] = tmp[i];
  s_n = n;
}

static void pushMsg(const String& who, const String& text) {
  if (s_n >= CHAT_MAX) {
    for (int i = 1; i < CHAT_MAX; i++) s_msgs[i - 1] = s_msgs[i];
    s_n = CHAT_MAX - 1;
  }
  s_msgs[s_n++] = who + ": " + text;
  s_scroll = 0;
  histAppend(s_msgs[s_n - 1]);
}

static void onMessage(char* topic, byte* payload, unsigned int len) {
  if (s_vtopic.length() && strcmp(topic, s_vtopic.c_str()) == 0) {
    int vms = voice_on_chunk(topic, payload, len);
    if (vms > 0) {
      char vt[24];
      snprintf(vt, sizeof(vt), "[语音] %.1f秒", vms / 1000.0f);
      pushMsg(voice_last_sender(), vt);
      Sound::ok();
      s_scroll = 0;
    }
    return;
  }
  {
    String tp(topic);
    if (tp.startsWith(PRESENCE_PREFIX)) {
      String nick = tp.substring(strlen(PRESENCE_PREFIX));
      String v; for (unsigned int i = 0; i < len && i < 8; i++) v += (char)payload[i];
      peerSet(nick, v.startsWith("online"));
      return;
    }
  }
  String s;
  for (unsigned int i = 0; i < len; i++) s += (char)payload[i];
  int bar = s.indexOf('|');
  if (bar < 0) { pushMsg("anon", s); return; }
  pushMsg(s.substring(0, bar), s.substring(bar + 1));
}

static String macNick() {
  uint64_t mac = ESP.getEfuseMac();
  char b[16];
  snprintf(b, sizeof(b), "ADV-%04X", (uint16_t)(mac & 0xFFFF));
  return String(b);
}

static bool mqttConnect() {
  if (!Net::online()) { s_status = "无 WiFi"; return false; }
  if (s_mqtt.connected()) return true;
  s_mqtt.setServer(MQTT_HOST, MQTT_PORT);
  s_mqtt.setCallback(onMessage);
  String cid = s_nick + "-" + String(esp_random() % 1000);
  s_status = "连接中…";
  draw();
  String willTopic = String(PRESENCE_PREFIX) + s_nick;
  if (s_mqtt.connect(cid.c_str(), willTopic.c_str(), 1, true, "offline")) {
    s_topic  = String("advpocketos/room") + String(Settings::channel());
    s_vtopic = s_topic + "/v";
    s_mqtt.subscribe(s_topic.c_str());
    s_mqtt.subscribe((String(PRESENCE_PREFIX) + "+").c_str());
    s_mqtt.subscribe(s_vtopic.c_str());
    voice_init(&s_mqtt, s_vtopic.c_str(), s_nick.c_str());
    s_mqtt.publish(willTopic.c_str(), "online", true);
    s_status = "在线 " + s_nick;
    return true;
  }
  s_status = "MQTT 连接失败";
  return false;
}

static void draw() {
  UI::starfield(millis());
  char t[40];
  snprintf(t, sizeof(t), "聊天 %s %s", s_nick.c_str(), s_pyMode ? "[中]" : "[EN]");
  UI::title(t);

  // 消息区（3 行 × 24px，16px 字——全站 UI 标准：最多 3 行、16px 起）
  int first = s_n - 3 - s_scroll * 1;
  if (first < 0) first = 0;
  UI::c().setClipRect(0, 18, SCREEN_W, 72);
  for (int i = 0; i < 3; i++) {
    int idx = first + i;
    if (idx >= s_n) break;
    UI::t16(4, 20 + i * 24, s_msgs[idx].c_str(), i == 2 ? UI::C_WHITE : UI::C_DIM);
  }
  UI::c().clearClipRect();

  // 输入条
  UI::c().drawRect(2, 100, 236, 20, UI::C_WHITE);
  UI::c().fillRect(3, 101, 234, 18, 0x18E3);
  String shown = s_input;
  bool rec = voice_is_recording();
  uint16_t barCol = s_input.length() ? UI::C_YELLOW : UI::C_DIM;
  if (rec) {
    char rb[36];
    snprintf(rb, sizeof(rb), "● 录音 %.1fs  松开F发送", voice_record_ms() / 1000.0f);
    shown = rb; barCol = UI::C_RED;
  } else {
    if (s_typing) shown += "_";
    if (!shown.length()) shown = "字母输入 Enter发 · 按住F说话";
  }
  UI::t12(6, 104, shown.c_str(), barCol);

  // 拼音候选条（= 键切换中英）
  if (s_pyMode) {
    char cb[96];
    int n = snprintf(cb, sizeof(cb), "拼%s", s_py);
    for (int i = 0; i < s_cand.cnt; i++)
      n += snprintf(cb + n, sizeof(cb) - n, " %d:%s", i + 1, s_cand.list[i]);
    if (!s_cand.cnt) snprintf(cb + n, sizeof(cb) - n, " 输字母");
    else {
      int pages = (s_cand.total + PY_CAND_MAX - 1) / PY_CAND_MAX;
      if (pages > 1) snprintf(cb + n, sizeof(cb) - n, " ↑↓%d/%d", s_page + 1, pages);
    }
    UI::t12(6, 88, cb, UI::C_GREEN);
  }

  char sb[140];
  const char* hint = "↑↓翻页  F说话  ALT回放  =中英  Enter发  `退出";
  if (s_mqtt.connected()) snprintf(sb, sizeof(sb), "%d人在线 · %s   %s", onlineCount(), s_nick.c_str(), hint);
  else                   snprintf(sb, sizeof(sb), "%s   %s", s_status.c_str(), hint);
  UI::statusBarScroll(sb, millis());
  UI::push();
}

void enter() {
  s_nick = Settings::nick().length() ? Settings::nick() : macNick();
  s_n = 0;
  histLoad();
  s_input = "";
  s_scroll = 0;
  s_typing = false;
  s_status = Net::online() ? "连接中…" : "无 WiFi";
  draw();
  if (Net::online()) mqttConnect();
  draw();
}

bool loop() {
  if (s_mqtt.connected()) {
    s_mqtt.loop();
    static uint32_t hb = 0;
    if (millis() - hb > 25000) {
      hb = millis();
      String wt = String(PRESENCE_PREFIX) + s_nick;
      s_mqtt.publish(wt.c_str(), "online", true);
      peerTick();
    }
    static uint32_t t = 0;
    if (millis() - t > 350 && !voice_is_playing() && !voice_is_recording()) { t = millis(); draw(); }
  } else {
    static uint32_t rt = 0;
    if (millis() - rt > 5000) {
      rt = millis();
      if (mqttConnect()) { draw(); }
    }
  }

  // ---- PTT：按住 Fn 说话 ----
  M5Cardputer.update();
  bool fnKey = M5Cardputer.Keyboard.isPressed() && M5Cardputer.Keyboard.keysState().fn;

  // ---- ALT：回放刚录的那条（原 P 键占用拼音输入，已改）----
  bool altKey = M5Cardputer.Keyboard.isPressed() && M5Cardputer.Keyboard.keysState().alt;
  if (altKey && !s_altPrev) {
    if (voice_play_last()) Sound::key();
    else { s_status = "没有可回放的录音"; Sound::err(); }
    draw();
  }
  s_altPrev = altKey;
  if (fnKey && !s_fnPrev && !voice_is_recording()) {
    if (voice_start_record()) s_status = "录音中";
    else { s_status = "麦克风启动失败"; Sound::err(); }
    draw();
  } else if (!fnKey && s_fnPrev && voice_is_recording()) {
    int vms = voice_stop_and_send();
    if (vms > 0) {
      char vt[24];
      snprintf(vt, sizeof(vt), "[语音] %.1f秒", vms / 1000.0f);
      pushMsg(s_nick, vt);
      Sound::ok();
      s_status = "在线";
    } else {
      s_status = "没录到内容";
      Sound::err();
    }
    draw();
  }
  s_fnPrev = fnKey;

  voice_loop();
  if (voice_is_recording()) {
    static uint32_t vt2 = 0;
    if (millis() - vt2 > 400) { vt2 = millis(); draw(); }
  }

  KeyEvt e;
  if (inputPoll(e)) {
    if (e.back) {
      if (s_mqtt.connected()) {
        String wt = String(PRESENCE_PREFIX) + s_nick;
        s_mqtt.publish(wt.c_str(), "offline", true);
        delay(80);
      }
      s_mqtt.disconnect();
      return false;
    }
    if ((e.up || e.down) && s_pyMode && s_cand.total > PY_CAND_MAX) {
      int pages = (s_cand.total + PY_CAND_MAX - 1) / PY_CAND_MAX;
      s_page = e.down ? (s_page + 1) % pages : (s_page + pages - 1) % pages;
      pinyin_search(s_py, s_page, &s_cand);
      Sound::key(); draw();
    }
    else if (e.up)        { s_scroll = min(s_n - 1, s_scroll + 1); Sound::key(); draw(); }
    else if (e.down) { s_scroll = max(0, s_scroll - 1); Sound::key(); draw(); }
    else if (e.del)  {
      if (s_pyMode && s_pyLen > 0) { s_py[--s_pyLen] = 0; s_page = 0; if (s_pyLen) pinyin_search(s_py, 0, &s_cand); else s_cand.cnt = 0; }
      else { utf8Pop(s_input); }
      s_typing = true; Sound::key(); draw();
    }
    else if (e.ok) {
      if (s_input.length()) {
        String payload = s_nick + "|" + s_input;
        bool sent = false;
        if (s_mqtt.connected()) sent = s_mqtt.publish(s_topic.c_str(), payload.c_str());
        if (sent) {
          pushMsg(s_nick, s_input);
          Sound::ok();
        } else {
          s_status = "发送失败";
          Sound::err();
        }
        s_input = "";
        s_typing = false;
        draw();
      }
    } else if (e.space) {
      if (s_input.length() < 60) s_input += ' ';
      s_typing = true;
      Sound::key();
      draw();
    } else if (e.ch == '=') {              // = 切换 中文拼音 / 英文
      s_pyMode = !s_pyMode;
      s_pyLen = 0; s_py[0] = 0; s_cand.cnt = 0; s_page = 0;
      Sound::key(); draw();
    } else if (e.ch) {
      if (s_pyMode) {
        if (e.ch >= '1' && e.ch <= '4' && s_cand.cnt) {     // 数字选字
          int k = e.ch - '1';
          if (k < s_cand.cnt) s_input += s_cand.list[k];
          s_pyLen = 0; s_py[0] = 0; s_cand.cnt = 0; s_page = 0;
        } else if ((e.ch >= 'a' && e.ch <= 'z') || (e.ch >= 'A' && e.ch <= 'Z')) {
          if (s_pyLen < (int)sizeof(s_py) - 1) {
            s_py[s_pyLen++] = (e.ch >= 'A' && e.ch <= 'Z') ? (char)(e.ch + 32) : e.ch;
            s_py[s_pyLen] = 0;
          }
          s_page = 0; pinyin_search(s_py, 0, &s_cand);
        }
      } else {
        if (s_input.length() < 60) s_input += e.ch;
      }
      s_typing = true;
      Sound::key();
      draw();
    }
  }
  return true;
}

}  // namespace AppChat
