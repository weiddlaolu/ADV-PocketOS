// ADV PocketOS · 文件管理（SD 浏览 / 文本预览 / 删除 / 重命名 / 局域网共享）
// 依赖：config.h / ui.h / input.h / sound.h / net.h / apps.h / SD / WebServer
#include <M5Unified.h>
#include <SD.h>
#include <WebServer.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>
#include <WiFi.h>
#include "config.h"
#include "ui.h"
#include "input.h"
#include "sound.h"
#include "net.h"
#include "apps.h"

namespace AppFiles {

// ---------------- 列表 ----------------
#define MAXE 80
#define ROWS 3
static const char* K_UP = ";";
static const char* K_DN = ".";

struct Ent { String name; uint32_t size; bool dir; };
static Ent    s_e[MAXE];
static int    s_n = 0;
static int    s_cur = 0;
static int    s_top = 0;
static String s_dir = "/";
static String s_msg;
static uint32_t s_msgAt = 0;

// 预览
static bool   s_prev = false;
static String s_ptext[9];
static int    s_pn = 0, s_pTop = 0;

// 删除确认
static bool   s_armDel = false;

// 局域网 OTA
static int      s_instPct = -1;       // >=0 表示正在写入
static esp_ota_handle_t   s_otaH;
static const esp_partition_t* s_otaP = nullptr;
static size_t   s_otaDone = 0, s_otaTotal = 0;
static bool     s_otaBad = false;
static uint32_t s_restartAt = 0;
static void otaUpload();   // 前向声明

// 局域网
static bool      s_srvOn = false;
static int       s_upBytes = 0;
static String    s_upName;

static WebServer s_srv(80);
static String   s_cacheHtml;      // 目录页缓存（SD 列表很慢，15 秒内复用）
static String   s_cacheDir;
static uint32_t s_cacheAt = 0;

static void toast(const char* m) { s_msg = m; s_msgAt = millis(); }

// ---------------- 目录扫描 ----------------
static bool nameLess(const Ent& a, const Ent& b) {
  if (a.dir != b.dir) return a.dir;         // 目录在前
  return a.name.compareTo(b.name) < 0;
}

static void scan() {
  s_n = 0;
  File d = SD.open(s_dir);
  if (!d || !d.isDirectory()) { toast("打不开目录"); return; }
  File f = d.openNextFile();
  while (f && s_n < MAXE) {
    const char* nm = f.name();
    // SD 库在子目录内可能返回带路径的名字，取最后一段
    String s(nm);
    int slash = s.lastIndexOf('/');
    if (slash >= 0) s = s.substring(slash + 1);
    if (s.length() && s[0] != '.') {
      s_e[s_n].name = s;
      s_e[s_n].dir  = f.isDirectory();
      s_e[s_n].size = s_e[s_n].dir ? 0 : f.size();
      s_n++;
    }
    f.close();
    f = d.openNextFile();
  }
  d.close();
  // 插入排序（条目数不大）
  for (int i = 1; i < s_n; i++) {
    Ent k = s_e[i];
    int j = i - 1;
    while (j >= 0 && nameLess(k, s_e[j])) { s_e[j + 1] = s_e[j]; j--; }
    s_e[j + 1] = k;
  }
  s_cur = 0; s_top = 0;
}

// ---------------- 文本预览 ----------------
static bool isText(const String& n) {
  String l = n; l.toLowerCase();
  return l.endsWith(".txt") || l.endsWith(".md") || l.endsWith(".ini") ||
         l.endsWith(".cfg") || l.endsWith(".json") || l.endsWith(".log") ||
         l.endsWith(".csv") || l.endsWith(".m3u");
}

static void openText(const String& path) {
  File f = SD.open(path);
  if (!f) { toast("打不开"); return; }
  s_pn = 0; s_pTop = 0;
  s_ptext[s_pn] = "";
  while (f.available() && s_pn < 9) {
    char c = f.read();
    if (c == '\n') { s_pn++; if (s_pn < 9) s_ptext[s_pn] = ""; continue; }
    if (c == '\r') continue;
    if (s_ptext[s_pn].length() < 30) s_ptext[s_pn] += c;
  }
  f.close();
  if (s_pn < 9 && s_ptext[s_pn].length() == 0) { /* 末行为空不显示 */ }
  else s_pn++;
  s_prev = true;
}

// ---------------- 局域网共享 ----------------
static String urlEnc(const String& s) {
  String o;
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    if (isalnum((unsigned char)c) || c == '/' || c == '.' || c == '-' || c == '_') o += c;
    else { char b[4]; snprintf(b, sizeof(b), "%%%02X", (unsigned char)c); o += b; }
  }
  return o;
}

static String humanSize(uint32_t b) {
  char t[24];
  if (b < 1024) snprintf(t, sizeof(t), "%u B", (unsigned)b);
  else if (b < 1024UL * 1024) snprintf(t, sizeof(t), "%.1f KB", b / 1024.0);
  else snprintf(t, sizeof(t), "%.1f MB", b / 1048576.0);
  return String(t);
}

static void srvSendList() {
  if (s_cacheDir == s_dir && s_cacheHtml.length() && millis() - s_cacheAt < 15000) {
    s_srv.send(200, "text/html; charset=utf-8", s_cacheHtml);
    return;
  }
  String page;
  page.reserve(6000);
  page = "<!doctype html><meta charset=utf-8><title>ADV 文件</title>";
  page += "<style>body{font:15px/1.6 system-ui;background:#0d1117;color:#e6edf3;margin:16px}"
          "a{color:#58a6ff;text-decoration:none}li{margin:4px 0}input[type=file]{color:#e6edf3}"
          "code{color:#8b949e}</style>";
  page += "<h3>ADV PocketOS · " + s_dir + "</h3>";
  page += "<form method=post action=/up enctype=multipart/form-data>"
          "<input type=file name=f multiple> <button>上传到当前目录</button></form>";
  page += "<form method=post action=/ota enctype=multipart/form-data onsubmit=\"return confirm('确认升级固件？升级期间请勿断电')\">"
          "<input type=file name=f accept=\".bin\"> <button>升级固件(.bin)</button></form><ul>";

  if (s_dir != "/") page += "<li><a href=/?d=" + urlEnc(s_dir.substring(0, s_dir.lastIndexOf('/') ? s_dir.lastIndexOf('/') : 1)) + ">.. 上层</a></li>";

  File d = SD.open(s_dir);
  if (d) {
    int shown = 0;
    File f = d.openNextFile();
    while (f) {
      if (++shown > 150) { f.close(); page += "<li>（超过 150 项，仅显示前 150 条）</li>"; break; }
      String nm(f.name());
      int sl = nm.lastIndexOf('/');
      if (sl >= 0) nm = nm.substring(sl + 1);
      if (nm.length() && nm[0] != '.') {
        String full = s_dir;
        if (!full.endsWith("/")) full += "/";
        full += nm;
        if (f.isDirectory()) {
          page += "<li>📁 <a href=/?d=" + urlEnc(full) + ">" + nm + "</a></li>";
        } else {
          page += "<li>📄 <a href=/dl?f=" + urlEnc(full) + ">" + nm + "</a> <code>" +
                  humanSize(f.size()) + "</code> "
                  "<a href=/rm?f=" + urlEnc(full) + " onclick=\"return confirm('删除?')\">删除</a></li>";
        }
      }
      f.close();
      f = d.openNextFile();
    }
    d.close();
  }
  page += "</ul>";
  s_cacheHtml = page; s_cacheDir = s_dir; s_cacheAt = millis();
  s_srv.send(200, "text/html; charset=utf-8", page);
}

static void srvUpload() {
  HTTPUpload& up = s_srv.upload();
  if (up.status == UPLOAD_FILE_START) {
    s_upName = up.filename;
    int sl = s_upName.lastIndexOf('/');
    if (sl >= 0) s_upName = s_upName.substring(sl + 1);
    String path = s_dir;
    if (!path.endsWith("/")) path += "/";
    path += s_upName;
    if (SD.exists(path)) SD.remove(path);
    File out = SD.open(path, FILE_WRITE);
    if (!out) { toast("上传失败:开文件"); return; }
    out.close();
    s_upBytes = 0;
  } else if (up.status == UPLOAD_FILE_WRITE) {
    String path = s_dir;
    if (!path.endsWith("/")) path += "/";
    path += s_upName;
    File out = SD.open(path, FILE_APPEND);
    if (out) { out.write(up.buf, up.currentSize); out.close(); s_upBytes += up.currentSize; }
  } else if (up.status == UPLOAD_FILE_END) {
    s_cacheAt = 0;
    char t[48]; snprintf(t, sizeof(t), "收到 %s (%d B)", s_upName.c_str(), s_upBytes);
    toast(t);
  }
}

static void srvDelete() {
  String f = s_srv.arg("f");
  if (f.length() && SD.exists(f)) SD.remove(f);
  s_cacheAt = 0;
  String back = f.substring(0, f.lastIndexOf('/'));
  if (!back.length()) back = "/";
  s_srv.sendHeader("Location", "/?d=" + urlEnc(back));
  s_srv.send(302, "text/plain", "");
}

static void srvDownload() {
  String f = s_srv.arg("f");
  File file = SD.open(f);
  if (!file || file.isDirectory()) { s_srv.send(404, "text/plain", "not found"); return; }
  s_srv.sendHeader("Content-Disposition", "attachment; filename=\"" + f.substring(f.lastIndexOf('/') + 1) + "\"");
  s_srv.streamFile(file, "application/octet-stream");
  file.close();
}

static void srvRoot() {
  if (s_srv.hasArg("d")) s_dir = s_srv.arg("d");
  scan();
  srvSendList();
}

static void srvStart() {
  if (!Net::online()) { toast("先连 WiFi"); return; }
  s_srv.on("/",        srvRoot);
  s_srv.on("/dl",      srvDownload);
  s_srv.on("/rm",      srvDelete);
  s_srv.on("/ota", HTTP_POST, []() {
    if (s_restartAt) s_srv.send(200, "text/plain; charset=utf-8", "升级成功，设备将在 3 秒后重启");
    else             s_srv.send(500, "text/plain; charset=utf-8", "升级失败：固件无效或写入出错");
  }, otaUpload);
  s_srv.on("/up", HTTP_POST, []() {
    s_srv.sendHeader("Location", "/");
    s_srv.send(302, "text/plain", "");
  }, srvUpload);
  s_srv.begin();
  s_srvOn = true;
  toast("文件服务已启动");
}

static void srvStop() {
  s_srv.stop();
  s_srvOn = false;
  toast("文件服务已停止");
}

// ---------------- 固件镜像校验 ----------------
static void draw();   // 前向声明

static bool looksLikeApp(const uint8_t* b, size_t n) {
  if (n < 32 || b[0] != 0xE9) return false;          // ESP 镜像魔数
  for (size_t i = 0; i + 4 <= n; i += 4) {           // 应用描述符 0xABCD5432
    uint32_t v = (uint32_t)b[i] | ((uint32_t)b[i+1] << 8) |
                 ((uint32_t)b[i+2] << 16) | ((uint32_t)b[i+3] << 24);
    if (v == 0xABCD5432u) return true;
  }
  return false;
}

// ---------------- 局域网 OTA 上传 ----------------
static void otaUpload() {
  HTTPUpload& up = s_srv.upload();

  if (up.status == UPLOAD_FILE_START) {
    s_otaBad = false; s_otaDone = 0; s_otaTotal = up.totalSize;
    s_otaP = esp_ota_get_next_update_partition(nullptr);
    if (!s_otaP) { s_otaBad = true; toast("无可用升级分区"); return; }
    if (s_otaTotal && s_otaTotal > s_otaP->size) { s_otaBad = true; toast("固件过大"); return; }
    if (esp_ota_begin(s_otaP, OTA_SIZE_UNKNOWN, &s_otaH) != ESP_OK) { s_otaBad = true; toast("写入初始化失败"); return; }
    s_instPct = 0; draw();

  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (s_otaBad) return;
    if (s_otaDone == 0 && !looksLikeApp(up.buf, up.currentSize)) {
      s_otaBad = true; esp_ota_abort(s_otaH); s_instPct = -1; toast("不是应用固件"); return;
    }
    if (esp_ota_write(s_otaH, up.buf, up.currentSize) != ESP_OK) {
      s_otaBad = true; esp_ota_abort(s_otaH); s_instPct = -1; toast("写入失败"); return;
    }
    s_otaDone += up.currentSize;
    if (s_otaTotal) { s_instPct = (int)(s_otaDone * 100 / s_otaTotal); draw(); }

  } else if (up.status == UPLOAD_FILE_END) {
    if (s_otaBad) { s_instPct = -1; return; }
    if (esp_ota_end(s_otaH) != ESP_OK) { s_otaBad = true; s_instPct = -1; toast("固件校验失败"); return; }
    if (esp_ota_set_boot_partition(s_otaP) != ESP_OK) { s_otaBad = true; s_instPct = -1; toast("切换启动失败"); return; }
    s_instPct = 100; draw();
    s_restartAt = millis() + 3000;
  }
}

// ---------------- 绘制 ----------------
static void draw() {
  if (s_instPct >= 0) {                        // 安装进度
    UI::starfield(millis());
    UI::title("正在安装固件");
    UI::t12(10, 34, "请勿断电，勿拔卡", UI::C_RED);
    UI::c().drawRect(10, 58, 220, 20, UI::C_WHITE);
    int w = (int)(216.0f * s_instPct / 100.0f);
    if (w > 0) UI::c().fillRect(12, 60, w, 16, UI::C_GREEN);
    char pb[16]; snprintf(pb, sizeof(pb), "%d%%", s_instPct);
    UI::t16(SCREEN_W / 2 - 12, 86, pb, UI::C_WHITE);
    UI::statusBar("安装完成后自动重启");
    UI::push();
    return;
  }
  UI::starfield(millis());
  char t[48];
  if (s_srvOn) snprintf(t, sizeof(t), "共享 %s", WiFi.localIP().toString().c_str());
  else         snprintf(t, sizeof(t), "文件 %s", s_dir.c_str());
  UI::title(t);

  if (s_prev) {
    for (int i = 0; i < 6; i++) {
      int idx = s_pTop + i;
      if (idx >= s_pn) break;
      UI::t16(4, 22 + i * 18, s_ptext[idx].c_str(), UI::C_WHITE);
    }
    UI::statusBar("↑↓ 翻页   退格 返回    Enter 关闭");
    UI::push();
    return;
  }

  if (s_n == 0) {
    UI::t16(60, 50, "(空目录)", UI::C_DIM);
  }
  for (int i = 0; i < ROWS; i++) {
    int idx = s_top + i;
    if (idx >= s_n) break;
    int y = 24 + i * 24;
    bool sel = (idx == s_cur);
    if (sel) UI::c().fillRect(0, y - 2, SCREEN_W, 23, UI::C_TEAL);
    String line = s_e[idx].dir ? ("[" + s_e[idx].name + "]") : s_e[idx].name;
    if (line.length() > 14) line = line.substring(0, 13) + "…";
    UI::t16(4, y, line.c_str(), sel ? UI::C_YELLOW : UI::C_WHITE);
    if (!s_e[idx].dir) {
      String hs = humanSize(s_e[idx].size);
      UI::t12(SCREEN_W - UI::textW(hs.c_str(), 12) - 4, y + 2, hs.c_str(),
              sel ? UI::C_YELLOW : UI::C_DIM);
    }
  }

  if (s_srvOn) {
    UI::statusBar("请在电脑浏览器登录以上网址");
  } else if (s_armDel) {
    UI::statusBar(nullptr);
    UI::t12(SCREEN_W - UI::textW("再按 Enter 确认删除", 12) - 4, SCREEN_H - 13,
            "再按 Enter 确认删除", UI::C_RED);
  } else if (millis() - s_msgAt < 2500 && s_msg.length()) {
    UI::statusBar(nullptr);
    UI::t12(SCREEN_W - UI::textW(s_msg.c_str(), 12) - 4, SCREEN_H - 13, s_msg.c_str(), UI::C_GREEN);
  } else {
    UI::statusBar(nullptr);
    // "U" 单独绿色高亮，其余按原风格（灰色）
    const char* p1 = "按";
    const char* p2 = "U";
    const char* p3 = "键进入网盘模式";
    int w1 = UI::textW(p1, 12), w2 = UI::textW(p2, 12), w3 = UI::textW(p3, 12);
    int x = SCREEN_W - (w1 + w2 + w3) - 4;
    int y = SCREEN_H - 13;
    UI::t12(x,          y, p1, UI::C_DIM);
    UI::t12(x + w1,     y, p2, UI::C_GREEN);
    UI::t12(x + w1 + w2, y, p3, UI::C_DIM);
  }
  UI::push();
}

// ---------------- 入口 ----------------
void enter() {
  s_prev = false; s_cur = 0; s_top = 0; s_dir = "/"; s_armDel = false;
  if (!sdReady()) { toast("SD 卡未挂载"); }
  scan();
  draw();
}

bool loop() {
  if (s_restartAt && millis() > s_restartAt) esp_restart();
  if (s_srvOn) s_srv.handleClient();

  if (s_instPct >= 0) { delay(20); return true; }   // 写入中不响应按键

  KeyEvt e;
  inputPoll(e);
  if (!e.any) { delay(8); return true; }

  if (s_prev) {
    if (e.del) s_prev = false;
    else if (e.up && s_pTop > 0) s_pTop--;
    else if (e.down && s_pTop + 6 < s_pn) s_pTop++;
    else if (e.ok) s_prev = false;
    draw();
    return true;
  }

  int pages = (s_n + ROWS - 1) / ROWS;
  if (e.up)   { s_cur = (s_cur + s_n - 1) % (s_n ? s_n : 1); s_armDel = false; }
  if (e.down) { s_cur = (s_cur + 1) % (s_n ? s_n : 1); s_armDel = false; }

  if (s_n > 0) {                       // 保持选中项在可视区
    if (s_cur < s_top) s_top = s_cur;
    if (s_cur >= s_top + ROWS) s_top = s_cur - ROWS + 1;
  }
  (void)pages;

  if (e.del && s_n > 0 && !s_e[s_cur].dir) {
    if (!s_armDel) { s_armDel = true; Sound::key(); draw(); return true; }
    String path = s_dir;
    if (!path.endsWith("/")) path += "/";
    path += s_e[s_cur].name;
    if (SD.remove(path)) { toast("已删除"); Sound::ok(); }
    else { toast("删除失败"); Sound::err(); }
    s_armDel = false; scan(); draw(); return true;
  }

  if (e.ch == 'r' && s_n > 0) {
    String nn;
    if (uiInputText("重命名", s_e[s_cur].name.c_str(), nn, 40) && nn.length()) {
      String a = s_dir; if (!a.endsWith("/")) a += "/";
      String p1 = a + s_e[s_cur].name, p2 = a + nn;
      if (SD.rename(p1, p2)) { toast("已重命名"); Sound::ok(); }
      else { toast("重命名失败"); Sound::err(); }
      scan(); draw();
    } else draw();
    return true;
  }

  if (e.ch == 'u') { s_srvOn ? srvStop() : srvStart(); draw(); return true; }

  if (e.ok && s_n > 0) {
    String path = s_dir; if (!path.endsWith("/")) path += "/";
    path += s_e[s_cur].name;
    if (s_e[s_cur].dir) {
      s_dir = path; scan(); Sound::ok(); draw(); return true;
    }
    if (isText(s_e[s_cur].name)) { openText(path); Sound::ok(); draw(); return true; }
    toast("此类型暂不支持打开"); Sound::err(); draw(); return true;
  }

  if (e.back) {
    if (s_dir != "/" && s_dir.length()) {
      int sl = s_dir.lastIndexOf('/');
      s_dir = (sl <= 0) ? String("/") : s_dir.substring(0, sl);
      scan(); Sound::key(); draw(); return true;
    }
    if (s_srvOn) srvStop();
    return false;
  }

  if (e.any) draw();
  return true;
}

}  // namespace AppFiles
