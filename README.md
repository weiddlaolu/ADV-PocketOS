# ADV PocketOS · 固件说明（v1.6.0）

面向 **M5Stack Cardputer ADV**（ESP32-S3FN8 / 8MB Flash / **无 PSRAM**）的中文掌上系统固件。
全部界面中文，离线可用（除天气、聊天需联网）。

---

## 一、基本信息

| 项目 | 内容 |
|---|---|
| 适用硬件 | M5Stack Cardputer ADV（含键盘、135×240 屏、ES8311 音频、BMI270 六轴） |
| 芯片 | ESP32-S3FN8，8MB Flash，无 PSRAM |
| 开发框架 | Arduino-ESP32 3.x + PlatformIO，分区 `huge_app.csv` |
| 固件大小 | 约 2.5 MB（app）/ 2.62 MB（整片合并包） |
| 界面语言 | 简体中文（GB2312 全字库输入） |
| 授权 | GPL-3.0（因链接 ESP8266Audio） |

---

## 二、功能一览（10 个应用）

### 1. 时间
- NTP 自动对时（联网后）
- 公历 + 农历（内置 1900–2099 农历表）
- 大字时钟显示

### 2. 音乐（SD 卡）
- 播放 SD 卡 `/music` 目录下的 `.mp3` / `.wav`
- 三缓冲 PCM 直送，音质干净、无爆音
- 操作：`Enter` 播放、`空格` 停止、`,` `/` 调音量、`;` `.` 选曲、`` ` `` 退出
- 状态栏实时显示音量与剩余堆

### 3. 网络
- WiFi 扫描、连接、密码记忆（NVS 断电保存）
- 开机自动连接上次网络
- 关闭 WiFi 省电（`WIFI_PS_NONE`），连接更稳

### 4. 遥控器（红外）
- 板载 GPIO44 红外发射
- 内置 **170 个红外码库**（空调 / 电视），从 SD `/ir` 读取
- 空调支持温度 16–30℃、模式、风速
- 无接收头，不能学习新码

### 5. 易数
- 六十四卦查询（卦名、卦辞、象辞）

### 6. 游戏
| 游戏 | 说明 |
|---|---|
| 贪食蛇 | 方向键控制，吃食加分，撞墙结束 |
| 俄罗斯方块 | 左右移动、上旋转、下加速 |
| **华容道** | 3×3 共 9 格，1–8 八个数字 + 1 空格，随机打散必定有解，按顺序排好过关，实时显示步数 |
| 打砖块 | 长按左右键连续移动挡板，击碎全部砖块过关 |

### 7. 天气
- IP 定位（ip-api）→ Open-Meteo 取实时天气与预报
- 显示温度、天气状况、湿度、风力

### 9. 文件（v1.3 新增）
- 浏览 TF 卡：目录/文件列表，一屏 3 行大字，显示大小
- 打开文本：`.txt .md .json .log .csv .m3u .ini .cfg`，一屏 6 行
- 删除（按 `Del` 两次确认）、重命名（`r`，复用中文输入法）
- **网盘模式（按 `U`）**：设备开启网页服务，电脑/手机浏览器打开设备 IP 即可
  上传文件、下载文件、删除文件；不用拔卡、不用数据线
- ⚠️ 网盘模式需设备已连 WiFi；同一时刻只建议一台电脑操作

### 10. 设置（v1.5 新增）
- 亮度 8 档、音乐音量、自动息屏（10/15/30/60 秒）、按键音
- 聊天昵称、聊天频道 1~8
- 关于本机：版本、WiFi/IP、SD、电量与电压、可用内存

### 8. 聊天
- **语音消息（v1.6 新增）**：按住 `Fn` 说话、松开发送（≤8 秒）；收到自动播放，按 `P` 回放刚才那条
- MQTT 公共频道（`broker.emqx.io`，topic `advpocketos/room1`）
- **异地互联**：只要两台设备都能上网，就在同一个房间里
- **在线状态（v1.2 新增）**：状态栏显示「N人在线」；上线/退出自动广播，25 秒心跳，异常掉线由服务器代发离线
- 中文输入：GB2312 全字库（6763 字 / 9185 条拼音），`=` 切中英，`1–4` 选字，`↑↓` 翻页
- ⚠️ 公共频道：**无密码、无加密、任何人可收听**，在线人数和昵称也是公开的，不要发隐私信息

---

## 三、按键说明

| 按键 | 功能 |
|---|---|
| `;` | 上 |
| `.` | 下 |
| `,` | 左 |
| `/` | 右 |
| `Enter` | 确认 / 播放 |
| `` ` `` 或 `Opt` | 退出 / 返回 |
| `空格` | 停止播放（音乐）、空格输入（聊天） |
| `=` | 中英文输入切换（聊天） |

> ADV 的键盘是 TCA8418，方向键不是标准 HID 码，本固件按实测键码 `; . , /` 适配。

---

## 四、安装方法

### 方式 A：整片烧录（推荐给新机 / 救砖）
```
工具：esptool 或 M5Burner 的 "Custom firmware"
文件：ADV_PocketOS_v1.0_merged.bin
地址：0x0
参数：8MB Flash / DIO / 80MHz
```
命令行：
```bash
esptool.py --chip esp32s3 --port COM3 --baud 460800 write_flash \
  --flash_mode dio --flash_freq 80m --flash_size 8MB \
  0x0 ADV_PocketOS_v1.0_merged.bin
```
> ESP32-S3 原生 USB 若握手失败，按住 **G0** 再复位进入下载模式。

### 方式 B：M5Launcher 安装
```
把 ADV_PocketOS_v1.0_app.bin 放进 SD 卡 /apps 目录
M5Launcher 里选择该文件安装（写入 0x10000）
```

---

## 五、SD 卡目录结构

```
/music/    MP3 / WAV 音乐文件（文件名建议英文或数字）
/ir/       红外码库（ac/、tv/ 子目录，随包提供 170 个）
/apps/     M5Launcher 用的 app.bin
```

不插 SD 卡也能开机，只是没有音乐和红外码库。

---

## 六、已知限制

1. **无 PSRAM**：内存紧张，音乐播放时会占用较多堆（状态栏 `h` 值可观察）。
2. **电台功能已移除**：ESP8266Audio 在无 PSRAM 的 ADV 上处理 64kbps 网络流不稳定，本版不带电台。
3. **聊天不推送**：必须停留在聊天界面才能收消息，退出即断开，没有离线消息。
4. **聊天无隐私**：公共 MQTT 服务器，明文传输。
5. 红外只能发射，不能学习。

---

## 七、致谢与授权

- M5Unified / M5GFX / M5Cardputer（MIT）
- ESP8266Audio（GPL-3.0）
- ArduinoJson（MIT）
- PubSubClient（MIT）
- 天气数据：Open-Meteo

本固件因链接 GPL-3.0 的 ESP8266Audio，整体以 **GPL-3.0** 发布，源码随固件一并公开。

---

## 八、如何自己编译

本项目用 PlatformIO，需要 Python 3.10+。

```bash
pip install platformio
git clone https://github.com/weiddlaolu/ADV-PocketOS.git
cd ADV-PocketOS
pio run -e cardputer
```

**第三方库**（仓库里没放，运行时自动下载或手动装）：

| 库 | 版本 | 用途 |
|---|---|---|
| M5Unified | 0.3.1+ | 板级驱动（屏、键、音频、IMU） |
| M5Cardputer | 1.1.1+ | Cardputer 键盘/外设封装 |
| M5GFX | 0.2.x | 显示驱动 |
| ESP8266Audio | 1.9.7 | MP3 解码 |
| ArduinoJson | 7.x | JSON 解析（天气） |
| PubSubClient | 2.8 | MQTT 聊天 |

手动安装：

```bash
pio pkg install --library "m5stack/M5Unified"
pio pkg install --library "m5stack/M5Cardputer"
pio pkg install --library "earlephilhower/ESP8266Audio"
pio pkg install --library "bblanchon/ArduinoJson"
pio pkg install --library "knolleary/PubSubClient"
```

烧录（ESP32-S3 原生 USB 握手失败时，按住 G0 再复位）：

```bash
pio run -e cardputer -t upload
```

或者用 esptool 直写：

```bash
esptool.py --chip esp32s3 --port COM3 --baud 460800 write_flash \
  --flash_mode dio --flash_freq 80m --flash_size 8MB \
  0x10000 .pio/build/cardputer/firmware.bin
```
