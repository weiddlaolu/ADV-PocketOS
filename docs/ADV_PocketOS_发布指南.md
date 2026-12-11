# ADV PocketOS · 发布指南

目标：把这套固件正规地发布出去——**先 GitHub（放文件和源码）→ 再官方论坛（引流和反馈）→ 最后申请 M5Burner 收录（让所有人一键刷）**。

---

## 一、必须先想清楚的三件事

### 1. 授权：必须开源（GPL-3.0）

固件链接了 **ESP8266Audio**，它是 **GPL-3.0**。GPL 要求：**分发二进制时，必须同时提供完整源代码**，且整体以 GPL-3.0 授权。

```
✅ 可以做：免费发布、放 GitHub、写"版权所有"
❌ 不能做：只发 bin 不发源码、闭源卖钱、加限制性条款
```
如果你想商业化（收费卖固件），必须先把 ESP8266Audio 换成许可更宽松的音频方案（如 ESP32-audioI2S，MIT/LGPL 需确认），否则整个固件都得 GPL。

### 2. 商标与身份

```
✅ 可以说：为 M5Stack Cardputer ADV 开发的第三方固件
❌ 不能说：M5Stack 官方固件 / 官方合作（未经授权）
❌ 不要用 M5Stack 的 Logo 做自己的图标
```

### 3. 免责与风险提示（论坛发帖必须写）

```
· 刷机有风险，自行承担
· 聊天走公共 MQTT，无隐私保障
· 红外码库来自公开资料，不保证适配所有机型
```

---

## 二、准备物料（发布前一次性备齐）

```
1. ADV_PocketOS_v1.0_merged.bin     整片烧录包（0x0）
2. ADV_PocketOS_v1.0_app.bin        M5Launcher 用的 app 包（0x10000）
3. 源码 zip                          整个 PlatformIO 工程
4. README.md                         固件说明（已写好）
5. CHANGELOG.md                      版本说明（已写好）
6. LICENSE                           GPL-3.0 全文
7. 截图 4~6 张                        主菜单、音乐、华容道、遥控器、聊天
8. 一段 15~30 秒演示视频（可选）        刷机后实操，最有说服力
9. MD5 值                             放在 README 和帖子正文里
```

当前固件 MD5：
```
merged : 8c14905c96a41a7b5b4c8c4dcfb3c156
app    : 2bbd0f52de154ef597d001aab15de3d0
```

---

## 三、发布步骤

### 第 1 步：建 GitHub 仓库

```
仓库名建议：ADV-PocketOS
公开（Public），因为 GPL
目录结构：
  /src  /include  /lib  platformio.ini
  /docs  README.md  CHANGELOG.md  LICENSE
  /firmware  （只放 bin，或用 Release）
```

```bash
git init
git add .
git commit -m "ADV PocketOS v1.0.0"
git branch -M main
git remote add origin https://github.com/<你的账号>/ADV-PocketOS.git
git push -u origin main
```

> 记得先删掉 `.pio/`（编译缓存，几百 MB）和任何含 WiFi 密码、MQTT 账号的文件。
> `.gitignore` 里加：`.pio/  *.bin  .vscode/  build*.log`

### 第 2 步：打 Release（关键——论坛只能放链接）

```
GitHub → Releases → Draft a new release
  Tag: v1.0.0
  标题: ADV PocketOS v1.0.0 — 中文掌上系统 for Cardputer ADV
  附件: merged.bin / app.bin / source.zip
  正文: 直接把 CHANGELOG 内容贴进去
```

### 第 3 步：发官方论坛

**地址**：https://community.m5stack.com

```
板块选择：
  · Cardputer / Cardputer ADV 相关板块（有就选这个）
  · 没有的话选 "Projects" 或 "Showcase"

标题（中英双语更醒目）：
  [Cardputer ADV] ADV PocketOS v1.0 — 中文掌上系统（8 个应用）/ Chinese Pocket OS

正文模板见下节，直接可用。
```

### 第 4 步：申请 M5Burner 收录（可选，但价值最大）

M5Burner 是官方的固件分发工具，被收录后用户能一键刷机。

```
途径 A：在论坛帖子下 @ 官方人员（M5Stack 的员工常在论坛活跃）
途径 B：GitHub 提 issue 到 m5stack/M5Burner 或在论坛 "Feature Request" 区申请
需要提供：
  · 固件 bin（merged）
  · 一段说明（干什么用的、适用机型）
  · 图标 128×128 PNG
  · 版本号与更新日志
  · 源码地址
```

### 第 5 步：国内渠道（可选）

```
· 立创开源 / 嘉立创硬件社区（如果有硬件改造）
· B 站发演示视频，简介里放 GitHub 链接
· 酷安 / 什么值得买 的 M5Stack 话题
```

---

## 四、论坛发帖正文模板（可直接复制）

```markdown
【标题】
[Cardputer ADV] ADV PocketOS v1.0 — 中文掌上系统 / Chinese Pocket OS for Cardputer ADV

【正文】

## 这是什么
为 M5Stack Cardputer ADV 写的第三方中文固件，全中文界面，8 个应用，开箱即用。

## 功能
| 应用 | 说明 |
|---|---|
| 时间 | NTP 对时 + 农历 |
| 音乐 | SD 卡 MP3/WAV 播放，三缓冲直送，音质干净 |
| 网络 | WiFi 扫描/连接/记忆 |
| 遥控器 | 170 个红外码库（空调 7 品牌 + 电视 7 品牌） |
| 易数 | 六十四卦 |
| 游戏 | 贪食蛇 / 俄罗斯方块 / 华容道 / 打砖块 |
| 天气 | IP 定位 + Open-Meteo |
| 聊天 | MQTT 异地互联，GB2312 全字库拼音输入 |

## 下载
GitHub Release：<链接>
- ADV_PocketOS_v1.0_merged.bin（整片烧录，0x0）
- ADV_PocketOS_v1.0_app.bin（M5Launcher 安装，0x10000）
MD5: 8c14905c96a41a7b5b4c8c4dcfb3c156

## 烧录
esptool.py --chip esp32s3 --port COM3 --baud 460800 write_flash \
  --flash_mode dio --flash_freq 80m --flash_size 8MB \
  0x0 ADV_PocketOS_v1.0_merged.bin

（ESP32-S3 原生 USB 握手失败时，按住 G0 再复位进入下载模式）

## 说明
- 目标硬件：Cardputer ADV（ESP32-S3FN8，8MB，无 PSRAM）
- 本版不含网络电台：ESP8266Audio 在无 PSRAM 机器上处理 64kbps 网络流不稳定，为保证音乐与系统稳定暂时移除
- 聊天使用公共 MQTT 服务器，无隐私保障，请勿发送敏感信息

## 授权
GPL-3.0（链接了 GPL 的 ESP8266Audio），源码已公开：<GitHub 链接>

## 已知问题 / 欢迎反馈
- 聊天需停留在界面内才能收消息，无离线消息
- 红外只能发射，不能学习
欢迎在本帖回复问题，或到 GitHub 提 issue。
```

---

## 五、发布后要做的事

```
1. 盯帖 3 天：M5 社区反馈很快，问题集中在前 48 小时
2. 建 issue 模板：Bug / 功能建议 两类就够
3. 版本号规范：修 bug +0.0.1，加功能 +0.1.0
4. 每次发版同步更新：GitHub Release + 论坛帖子 + M5Burner
```

---

## 六、容易被忽略的坑

| 坑 | 后果 | 规避 |
|---|---|---|
| 忘了删 `config.h` 里的 WiFi 密码 | 泄露自己的网络 | 发布前全局搜 `ssid` `password` |
| `.pio/` 一起提交 | 仓库几百 MB，clone 极慢 | `.gitignore` |
| 只发 bin 不发源码 | 违反 GPL | Release 里放 source.zip |
| 说"官方固件" | 商标风险 | 明确写"第三方" |
| 论坛直接传 2.6MB 附件 | 有些板块限制大小 | 放 GitHub Release，正文给链接 |
| 没写适用机型 | 有人刷到老款 Cardputer 变砖 | 标题和正文第一行写清楚 **ADV** |
