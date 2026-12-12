# Olafi · UV-K10 Pro

Olafi 使用 UV-K10 Pro 的 PY32F071 / BK4829 驱动与原有配置格式，在上层移植 losehu 的用户操作和资源。固件面向带 GPS 与 Si4732 的 UV-K10 Pro，以及引导程序 8.01.10。源码基线是 TonTo `026accb` 加当时工作区的输入法相关改动，losehu 基线是 `49222a9f431a006dfaaaa665b839e4953b1a1882`。[losehu 上游](https://github.com/losehu/uv-k5-firmware-custom/tree/49222a9f431a006dfaaaa665b839e4953b1a1882)

## 刷机

1. 正常开机并接 USB-C，在 [Olafi Studio](https://iittu.github.io/uvk10pro-Olafi-firmware/) 读取、保存已比对的出厂校准。
2. 关机后按住 PTT 开机进入 DFU。点击「选择设备并刷写」，确认进入正常开机。
3. 点击「安装资源与所选 App」。Olafi 的片外资源包包含 losehu 字库、拼音、菜单译文和卫星运算表。升级旧版时也须安装本版资源。在资源完成之前显示英文。完成时网页回读每个资源块和安装的 App。
4. 需要开机两行文字或图片时，用「定制」页写入。机身「开机显示」选择「文字」或「图标」。

网页刷写和备份在本地 Chrome 或 Edge 与设备之间通过 Web Serial 进行。下载包含原始主固件、资源包、App、产物清单和 SHA-256。普通 App 仍占 0–44 号槽，每槽 8 KiB，保留旧字库的 45 号槽。资源分区为片外 NOR `0x102000–0x122fff`，即本单镜像配置中停用的多启动槽。Studio 会检查占用并拒绝覆盖其他固件的数据。主板原厂校准和原厂字库地址沿用 K10 布局。

## 本版操作

Olafi v0.2.2-dev 的主页使用 K10 Pro 面板键位。短按 **MENU** 进入 F4 分类，例如「应用」「定位蓝牙」「信道」「按键」。左右翻项，MENU 进入或确认，EXIT 逐级返回，再进分类会记住上次选中的项目。「全部」保留 Olafi 原有的编号顺序，开头是 losehu 的「步进频率」。应用列表、短信、信令和卫星跟踪均在「应用」内。

| 主屏按键 | 功能 |
| --- | --- |
| 主页左键、右键 | 上一个、下一个已存信道，长按连续切换。频率模式下按步进减、加。 |
| A/B、V/M、BAND | 切换活动行、信道／频率模式和频段 |
| 短按 #，再按数字；长按 # | 直接输入频率或信道；锁键 |
| 0、1、2、3 | FM 广播、静噪等级、K10 APRS、解调模式 |
| 4、5、6 | 一键对频、亚音扫描、天气信道 |
| 长按 6（WX） | 直接打开 F4 应用列表。选中已安装的 App 后按 MENU 运行 |
| 7、8、9 | 发射功率、频谱、呼叫信道 |
| 两个侧键和第三侧键 | 在菜单分别配置短按和长按。沿用 K10 三键的硬件检测 |
| 长按 MENU | 执行「菜单长按」中的设置 |

**APRS 后台位置报告。** 先在主页选好 APRS 的 FM 发射频率、功率和带宽。主屏按 **2** 打开内置 APRS，按 **1** 设置呼号，按 **2** 选择实时 GPS 或已保存位置。按 **5** 输入 **15–3600 秒** 的整数，MENU 保存，EXIT 取消，星号退一位。输入 **0** 并保存即可关闭。在另一信道重新保存会绑定当时的发射频率。此前的 1、5、10、30 分钟设置会自动换算为秒，旧记录缺少功率和带宽，迁移时使用低功率和宽带。重启后重新计满一个周期再发。

退出 APRS 后，主页空闲时中间一行显示 **APRS**。可以切换信道、切换 A/B 或进入普通设置菜单。到期时电台检查当前接收和目标频率，空闲才发送，然后返回原来的 VFO。PTT、通话、扫描、专用 App 或深度休眠会让信标等候。恢复后只发一包，按成功发送的时间计算下一周期。实时 GPS 模式会保持定位模块工作并等有效定位，固定位置模式沿用用户保存的坐标。APRS 收包解码仍在 APRS 页面运行。单独安装的 F4「APRS TX」App 有自己的前台定时器。

**保存和修改位置。** 主页短按 **2** 进入内置 APRS。有有效定位时按 **6**，看到「位置已存」，顶栏变为 **MEM**。下次信标将使用这组固定坐标，按 **2** 可切回实时 **GPS**。按 **3** 可查看和修改，数字键覆盖当前位，左退右进，# 切换当前半球，星号载入实时定位，MENU 保存，EXIT 取消。无定位或坐标已过期时，按 6 会提示「尚未定位」并保留原记录。

**GPS 首次定位。** 在「定位蓝牙」打开定位信息页，左右键切换详情，查看从模块本次上电到第一条有效坐标的秒数。后台 GPS 已开启时，这个计时从实际供电开始。固件直接接收有效 GGA 或 RMC 坐标，UTC 校时使用带日期的 RMC。进入定位页即可开始搜星，短波芯片探测推迟到打开详情页。当前版本已回放 NMEA 输入，室外冷启动和热启动耗时待实机测量。

**语音 PTT 验收。** 打开定时信标，退出内置 APRS。用另一台手台收到一次信标后，在主页按住 PTT 讲话，再切到另一个 FM 信道重复。ARM 回放检查发包后进入语音时的麦克风、静音、音调与 FSK 寄存器，以及松键后重新开启数字接收。空口人声需由对端确认。

**后台短信。** 同频 FM 待机时，主固件接收 losehu 的 52 字节 FFSK 短信，主屏显示未读数。从「短信」打开最近的收件。内存保留最近 10 条收发记录，关机后清空。前台支持编辑、发送与可选自动回执。待机接收不自动发射回执。双守候时只接收当时正在监听的频率。

**机上多普勒。** 从 Studio「定制」导入含 1–45 颗近地卫星的标准二行或带星名三行 TLE 文件，可填写备用经纬度和海拔。连接网页后同步 RTC，或使用 GPS 校时。在主界面设好所选卫星的名义上下行频率，从「卫星跟踪」进入。左右切换卫星，MENU 切换列表和方位图，# 查看校正后的上下行频率。机身每秒运行 losehu 的近地 SGP4 方程，并计算方位角、仰角、斜距和径向速度。实心标记表示星在地平线上方。GPS 或蓝牙定位有效时优先用其经纬度，站高按海平面计算。备用站使用填写的海拔。

网页支持按卫星编号填写下行 MHz、上行 MHz 和可选发射亚音 Hz。换星时同步换频，按所在频段选择 K10 前端与发射校准；上行填 0 为只收。未配频率的卫星沿用当前 VFO。也可直接导入 losehu 多普勒分支的 EEPROM 镜像，读取各星的 TLE、收发频率和发射亚音。卫星在地平线上方时校正下行，按 PTT 时校正上行，仍检查本机发射频率限制。轨道周期限 225 分钟以内，历元与手台 UTC 相差超过 30 天会提示更新。旧的过境 JSON 或 losehu EEPROM 逐点表仍可从网页导入，用独立的 **SatPass** App 跟踪。

**频谱。** 主屏按 8 打开。1/7 改扫描步进，2/8 改平移步长，3/9 以 1 dB 调整纵轴上限，*/# 调触发门限，5 输入频率。PTT 进入峰值单频监听，MENU 依次选择 LNA-s、LNA、PGA、IF，左右键调值；EXIT 逐级返回。此处的 PTT 用于监听。

**广播与短波。** 默认安装 **SW Radio** 时，主屏按 0 进入 Si4732 FM。App 内按 0 循环 FM、AM 和单边带，单边带下按 # 切换 LSB/USB。左右调谐，1/7 调步进，2/8 调衰减，3/9 在 FM/AM 寻台，4 切换信号表，5 直接输入 kHz、MENU 确认，6 改 AM/SSB 带宽，两个侧键在 SSB 下微调 BFO。界面使用 losehu 的波段名称与范围、RDS 节目类型和广播文字。RDS 时间、台名和文字需电台实际播发。独立的 **BroadcastFM** App 保留 FM 存台、扫台和信道模式。

| K10 Pro 功能 | 本版保留的行为 |
| --- | --- |
| 高功率档 | 菜单「发射功率」可选「高 10W」，调用本机校准高档。实际输出功率需按频段用仪表测量。 |
| GPS、蓝牙、APRS | 使用 K10 内置 GNSS、BLE 写频与定位、APRS 页面和定时位置报告。 |
| App 安装 | 网页目录可安装 83 个编译成品，也支持本机兼容的 FAP1 文件。普通可安装槽为 0–44，按需选装。 |
| 中文、开机设置、MDC1200 | 使用 losehu 字形、拼音与信令格式。中文信道名、自定义两行开机文字、开机图片及 MDC ID/联系人均可配置。普通 PTT 首尾码要在「首尾音」选 MDC。 |

本版是供实机验收的测试固件。建议先在同频双机上验证待机收件和 MDC 互通，再用已知电台验证短波、FM RDS，用近期 TLE 和有效定位验证过境。射频功率、真实过境跟踪和实体屏幕观感仍需实机测试。

## 构建与复现

本地需要 ARM GNU Toolchain 13.3、CMake、Ninja、Python 3.10+。重放 ARM 成品使用 Unicorn 2.1.4 和 pyelftools。重新生成随源码提供的 SGP4 运算表时需要 pycparser 2.23。

```sh
cmake --preset Olafi
cmake --build --preset Olafi --parallel
python3 tools/package_olafi.py --build-apps
python3 tests/olafi_lcd.py build/Olafi --frames build/Olafi/screens
python3 tests/k10_aprs_beacon.py build/Olafi
python3 tests/olafi_aprs_ptt.py build/Olafi/f4hwn.k10.elf
python3 tests/olafi_gps_position.py build/Olafi
python3 tests/k10_panel_elf.py build/Olafi/f4hwn.k10.elf
node tests/olafi_web.mjs build/Olafi/OlafiLCD.bin build/Olafi/apps/olafi_mdc.app build/Olafi/test-tle.bin
python3 tests/olafi_features.py build/Olafi build/Olafi/test-tle.bin
python3 tools/package_olafi.py --site build/Olafi/studio --screenshot build/Olafi/screens/olafi-screen.png
python3 -m http.server 8765 --directory build/Olafi/studio
```
