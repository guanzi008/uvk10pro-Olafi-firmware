# Olafi · UV-K10 Pro

Olafi 使用 UV-K10 Pro 的 PY32F071 / BK4829 驱动与原有配置格式，在上层移植 losehu 的用户操作和资源。固件面向带 GPS 与 Si4732 的 UV-K10 Pro，以及引导程序 8.01.10。源码基线是 TonTo `026accb` 加当时工作区的输入法相关改动，losehu 基线是 `49222a9f431a006dfaaaa665b839e4953b1a1882`。[losehu 上游](https://github.com/losehu/uv-k5-firmware-custom/tree/49222a9f431a006dfaaaa665b839e4953b1a1882)

## 刷机

1. 正常开机并接 USB-C，在 [Olafi Studio](https://iittu.github.io/uvk10pro-Olafi-firmware/) 读取、保存已比对的出厂校准。
2. 关机后按住 PTT 开机进入 DFU。点击「选择设备并刷写」，确认进入正常开机。
3. 点击「安装资源与所选 App」。Olafi 用独立的片外资源分区保存 losehu 字库和拼音。在资源完成之前显示英文。完成时网页回读每个资源块和安装的 App。
4. 需要开机两行文字或图片时，用「定制」页写入。机身「开机显示」选择「文字」或「图标」。

网页刷写和备份在本地 Chrome 或 Edge 与设备之间通过 Web Serial 进行。下载包含原始主固件、资源包、App、产物清单和 SHA-256。普通 App 仍占 0–44 号槽，每槽 8 KiB，保留旧字库的 45 号槽。资源分区为片外 NOR `0x102000–0x121fff`，即本单镜像配置中停用的多启动槽。Studio 会检查占用并拒绝覆盖其他固件的数据。主板原厂校准和原厂字库地址沿用 K10 布局。

## 本版操作

| 按键 | 功能 |
| --- | --- |
| 数字，长按 F | 直接输入频率或信道，长按锁键 |
| 长按 0 或 F＋0 | FM 广播或已安装的短波接收 App |
| 长按 2/3/4 或 F＋2/3/4 | A/B、信道/频率、一键对频 |
| F＋5 | 频谱 |
| 长按 5 | 信道模式切换扫描表，VFO 模式配置扫描范围 |
| 长按 6/7/8/9 或 F＋6/7/8/9 | 功率、VOX、倒频、呼叫信道 |
| 长按 MENU | 切换解调模式 |
| F＋MENU | 短信 |
| F＋上/下 | 切换按键音 / 启动多普勒过境 |
| F＋EXIT | 反转菜单翻动方向 |
| F＋BAND / F＋A/B | MDC1200 / NOAA |
| F＋侧键 1 / 侧键 2 | K10 APRS / F4 App 菜单 |
| F＋* | 亚音扫描 |

**卫星过境文件**可选 losehu 扩容版 EEPROM 整镜像，或下列 JSON。频率单位为 10 Hz，逐点顺序为发射、接收。过境起点用 UTC，每份最多 477 点。运行前把对讲机的名义 RX/TX 调到相应卫星频率，App 在其附近跟踪时间序列。网页正常模式握手会同步 RTC。按 PTT 期间才允许上行，且用本机发射频率政策校验校正后的频率。

```json
{
  "name": "DEMO",
  "utc": "2026-12-12T06:00:00Z",
  "step": 2,
  "points": [[0, 14580000], [0, 14579998]]
}
```

## 验收范围

| 项目 | 当前范围 |
| --- | --- |
| 字库、中文信道、拼音 | 导入 losehu GB2312 主字库、ASCII 点阵、数字字形、拼音词表。K10 信道记录、应用绘制接口和改名编辑适配继续使用本机存储与按键。 |
| 主屏、菜单 | 双 VFO 和设置布局采用 losehu 的坐标、图标、标签和排列。K10 专有页面保留本机操作。 |
| 开机图和两行中文 | 图像以 128×64 分页格式存储，CRC 错误时退回文字画面。网页配置逻辑区和 K10 原厂资源区独立。 |
| 频谱和收音机 | 接入 losehu 快捷键。频谱采用 losehu 的实心柱绘制，调谐和扫描由 K10 驱动执行。FM/SW 界面使用 K10 适配版本。普通 FM 和 Si4732 AM/SW/SSB 通道均在目录内。 |
| 短信 | 移植 losehu 52 字节 FFSK 格式，支持发送、历史和接收回执。短信 App 打开时接收。 |
| MDC1200 | 支持单数据字 PTT/结束 ID、解码和联系人匹配。在网页设置本机 ID，并在机身「首尾音」选择 MDC 后启用普通 PTT 首尾码和主屏接收提示。 |
| 多普勒 | 根据导入的过境表和 RTC 跟踪双频。独立多普勒分支的机上 TLE 解算、多星和方位图未移植。 |
| K10 专有功能和 App | 保留 BLE、GPS、APRS、RTC、Si4732、原厂信道迁移、USB 与 F4 槽协议。主镜像已包含 Beam 兼容接口。 |

当前为试刷构建。ARM 仿真和主机协议测试不代替实机 RF 收发、设备写入和人机操作验收。建议在两台设备上核对短信和 MDC1200，其中一台使用 losehu 上游固件。

## 构建与复现

本地需要 ARM GNU Toolchain 13.3、CMake、Ninja、Python 3.10+。重放 LCD 使用 Unicorn 2.1.4 和 pyelftools。

```sh
cmake --preset Olafi
cmake --build --preset Olafi --parallel
python3 tools/package_olafi.py --build-apps
python3 tests/olafi_lcd.py build/Olafi --frames build/Olafi/screens
python3 tools/package_olafi.py --site build/Olafi/studio --screenshot build/Olafi/screens/olafi-screen.png
python3 -m http.server 8765 --directory build/Olafi/studio
```
