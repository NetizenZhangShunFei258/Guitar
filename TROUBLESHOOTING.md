# 问题记录

## 1. 无法烧录：Failed to connect to ESP32-S3: No serial data received

**现象**：`idf.py -p COM4 flash` 报 `A fatal error occurred: Failed to connect to ESP32-S3`

**根因**：

1. CH343P 串口芯片未装专用驱动。Windows 只会显示为通用的"USB 串行设备"，无法正确完成烧录握手。
2. USB-C 线只充电不传数据（很多充电宝送的线是两芯线）。

**解决办法**：

1. 下载安装 WCH CH343 驱动：https://www.wch.cn/downloads/CH343SER_EXE.html
2. 换一根支持数据传输的 USB-C 线
3. 设备管理器确认显示为 "CH343 USB-SERIAL CH340 (COM4)" 而非 "USB 串行设备"

---

## 2. `sdkconfig` 目标一直是 esp32，无法切换到 esp32s3

**现象**：多次执行 `idf.py set-target esp32s3` 后，sdkconfig 仍显示 `CONFIG_IDF_TARGET="esp32"`

**根因**：`idf.py` 必须在 ESP-IDF 环境中运行。普通 PowerShell 终端缺少 `IDF_PYTHON_ENV_PATH` 等环境变量，`set-target` 实际未执行。必须在 VSCode 的 **ESP-IDF Terminal** 中运行。同时还存在旧 build 缓存干扰。

**解决办法**：

1. 删除项目下的 `sdkconfig` 和 `build/` 目录
2. 在 VSCode 中 F1 → `ESP-IDF: Open ESP-IDF Terminal`
3. 在该终端里执行 `idf.py set-target esp32s3` 和 `idf.py build`

---

## 3. 编译报错：`esp_psram.h` 和 `esp_lcd_st7789.h` 找不到

**现象**：`fatal error: esp_psram.h: No such file or directory` 和 `esp_lcd_st7789.h: No such file or directory`

**根因**：ESP-IDF v6.0.1 API 变更：
- PSRAM 由系统自动初始化，不再需要手动调用 `esp_psram_init()`。旧头文件 `esp_psram.h` 已废弃。改用 `heap_caps_get_total_size(MALLOC_CAP_SPIRAM)` 查询容量。
- ST7789 面板驱动从 `esp_lcd` 内置组件中分离到组件管理器，`esp_lcd_st7789.h` 不再默认可用。

**解决办法**：

1. PSRAM：删除 `#include "esp_psram.h"` 和手动 `esp_psram_init()` 调用。
2. ST7789：改用手动发送初始化命令（不依赖 `esp_lcd_st7789.h`），通过 `esp_lcd_panel_io_tx_param` 和 `esp_lcd_panel_io_tx_color` 直驱面板。

---

## 4. LCD 背光亮但屏幕黑屏

**现象**：背光 LED 正常亮起，但屏幕无任何图像显示

**根因**：

1. ST7789 初始化序列不完整：缺少 PORCTRL (0xB2)、GCTRL (0xB7)、VCOMS (0xBB)、电源控制、Gamma 校正等关键寄存器配置。
2. SPI 模式：大部分 ST7789 模块需要 Mode 3（CPOL=1, CPHA=1），而非 Mode 0。
3. SPI 时钟过高：40MHz 在部分模块上导致时序错误。

**解决办法**：

1. 补齐完整的 ST7789 初始化序列（包含所有电源、Gamma 寄存器）
2. SPI Mode 3，时钟降至 20MHz
3. 初始化完成后先尝试 INVOFF (0x20)，不反转颜色

---

## 引脚连接速查

### LCD (ST7789) — 8P 杜邦线 → J1 排母

| LCD 引脚 | J1 排母位 | GPIO |
|---------|----------|------|
| GND | 22 | GND |
| VCC | 2 | 3.3V |
| SCL | 15 | GPIO9 |
| SDA | 16 | GPIO10 |
| RES | 17 | GPIO11 |
| DC | 18 | GPIO12 |
| CS | 19 | GPIO13 |
| BLK | 20 | GPIO14 |

### INMP441（已接入，L/R=3.3V 右声道模式）

| INMP441 | ESP32-S3 |
|---------|----------|
| VDD | 3.3V |
| GND | GND |
| SD (DATA) | GPIO4 |
| SCK (BCLK) | GPIO5 |
| WS (LRCK) | GPIO6 |
| L/R | 3.3V |

---

## 5. `mdns` 组件找不到 (ESP-IDF v6.0.1)

**现象**：`Failed to resolve component 'mdns' required by component 'main': unknown name`

**根因**：ESP-IDF v6.0 的 mDNS 组件名或可见性变更，无法在 REQUIRES 中直接引用。

**解决办法**：去掉 mDNS 依赖，改为直接显示 IP 地址（`192.168.4.1`）。

---

## 6. WiFi STA 模式 `ESP_ERR_NVS_NOT_INITIALIZED`

**现象**：调用 `esp_wifi_init()` 时崩溃，串口报 `ESP_ERR_NVS_NOT_INITIALIZED`。

**根因**：ESP32 WiFi 驱动依赖 NVS 存储校准数据和配置，启动前必须初始化 NVS。

**解决办法**：在 `wifi_init()` 开头添加 `nvs_flash_init()`，并处理分区不足的回退逻辑。

---

## 7. CMake 缓存残留导致旧错误反复出现

**现象**：修改 `CMakeLists.txt` 后编译仍报旧版本的错误（如已删除的组件名）。

**根因**：CMake 构建缓存 (`build/` 目录) 未与源码同步更新。

**解决办法**：手动删除 `build/` 目录和 `sdkconfig`，重新 `idf.py build`。

---

## 8. STA 模式 WiFi 间歇断连

**现象**：ESP32 连上手机热点后间歇断连，网页无法访问。

**根因**：WiFi 省电模式 (`PM`) 使 ESP32 周期性休眠，导致信标丢失和断连。

**解决办法**：`esp_wifi_start()` 后立即调用 `esp_wifi_set_ps(WIFI_PS_NONE)` 关闭省电模式。

---

## 9. STA 模式手机无法访问 ESP32 网页

**现象**：ESP32 已连接热点并获取 IP，但手机浏览器无法打开网页。

**根因**：部分手机系统不允许热点主机访问连接热点的设备（网络隔离）。

**解决办法**：改用 AP 模式——ESP32 自己开热点，手机直接连接访问固定 IP `192.168.4.1`。

---

## 10. 任务栈溢出导致 Core Panic (StoreProhibited)

**现象**：系统随机崩溃重启，串口报 `Guru Meditation Error: Core 1 panic'ed (StoreProhibited)`。

**根因**：**栈溢出是 ESP32 上最难排查的 bug**，因为不会显式报 "stack overflow"。
本项目中多处任务栈过小：

| 任务 | 原栈 | 栈上最大变量/帧 | 判定 |
|------|------|---------------|------|
| `mic_sim` | 8KB | `fft_result_t` 2KB + FFT 栈帧 + FPU save + ISR | ❌ 踩边界 |
| `http_task` | 4KB | `char resp[8192]` 8KB | ❌ 瞬间爆栈 |
| `sse_task` | 4KB | `char msg[4608]` 4.6KB | ❌ 瞬间爆栈 |

**解决办法**：

1. `mic_sim` 栈: 8KB → **16KB** (Core 1, FFT 运算)
2. `http_task` 栈: 4KB → **10KB** (8KB 响应 + 2KB 余量)
3. `sse_task` 栈: 4KB → **8KB** (4.6KB 消息 + 3KB 余量)

---

## 11. 双核架构：Core 0 跑 WiFi，Core 1 跑 FFT

**现象**：FFT 运算阻塞 WiFi 信标发送，导致 AP 热点消失。

**根因**：16384 点 FFT 单次约 15ms，全量运行在 Core 0 抢占了 WiFi 协议栈的 CPU 时间。

**解决办法**：使用 `xTaskCreatePinnedToCore(task, ..., core_id)`：

```
Core 0: WiFi 协议栈 (pri 23) + HTTP 服务器 (pri 5) + LCD 刷新
Core 1: 音频采集 (pri 5) + FFT 引擎 (pri 5)
```

WiFi 信标和 FFT 运算不再相互阻塞。

---

## 12. 真麦克风联调后反复重启（显示→黑屏→Splash→显示循环）

**现象**：INMP441 接入后可以短暂显示频率，几秒后屏幕变黑、重新出现 Splash 画面、然后又显示频率，周期复现。

**根因**：从模拟器切换到真实 I2S 驱动时，只扩了 `mic_sim` 的栈（8K→16K），忘了同步扩 `i2s_cap` 采集任务的栈。该任务仍然是 4KB 栈，内部调用 `audio_callback` → `fft_engine_process` → `fft_radix2`（14 层蝶形运算），每次 FFT 踩边界、多轮累积后触发 StoreProhibited → Core 0 task watchdog 超时 → 系统重启。

**解决办法**：

1. `i2s_cap` 任务栈：4KB → **16KB**
2. 立体声 raw buffer：从 `malloc` 改为 PSRAM 分配（64KB 不吃内部 SRAM）

| 任务 | 文件 | 原栈 | 改后 |
|------|------|------|------|
| `i2s_cap` | `i2s_mic.c:122` | 4096 | **16384** |
| `mic_sim` | `mic_sim.c:81` | 8192 | **16384** |
| `http_task` | `web_ui.c:243` | 4096 | **10240** |
| `sse_task` | `web_ui.c:164` | 4096 | **8192** |

**教训**：任何调用 FFT 处理链的任务都必须给 16KB 栈。FFT 蝶形运算 + Hann 窗 + HPS + 相位插值的栈帧约 4-6KB，加上回调链和 FPU save area，10KB 以下一律不安全。

---

## 13. INMP441 接入后频谱全满、频率始终为 0

**现象**：麦克风接入后频谱图全屏铺满连续色块无尖峰，频率数字始终显示 0.0 Hz，置信度极低。

**根因**：INMP441 的 I2S 输出格式是 **32 BCLK/声道**（24 位数据 + 8 位填充），但 ESP-IDF 的 `I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG` 在 `data_bit_width=16bit` 时自动推导 `slot_bit_width=16bit`。结果是 ESP32 以 16 BCLK 节奏读取，时钟与 INMP441 的实际输出不对齐 → 读到的全是**错位的随机比特** → FFT 输入是纯噪声 → 频谱全满无尖峰 → 置信度 < 0.3 → 频率显示 0。

**解决办法**：显式指定 `slot_bit_width = I2S_SLOT_BIT_WIDTH_32BIT`，匹配 INMP441 的真实输出格式。16 位数据宽 + 32 位槽宽 = 从每声道 32 BCLK 中读取前 16 位有效数据。

---

## 14. data 线输出恒为 0（排查 2 小时后定位）

**现象**：I2S 配置经多次修正后（槽宽 32bit、ws_width=32、slot_mask=LEFT），data 线数据始终全为 0。

**AI 错误诊断**：AI 断言"INMP441 的 WS 极性与标准 I2S 相反，数据手册写的是 LRCK=HIGH 时输出左声道"，据此将 `ws_inv` 改为 `true`。这个修改歪打正着有作用，但根因分析**完全编造**。

**用户实测发现真相**：
1. 万用表实测 L/R 对 GND = 3.3V → 用户主动将 L/R 从 GND 改接 3.3V，确认为**右声道输出模式**
2. 万用表实测 WS 对 GND = 1.5V（占空比 50% 方波，正常）
3. 查阅 INMP441 数据手册和网络资料 → 确认 WS 极性与标准 I2S **完全一致**（LRCK=LOW=左声道，LRCK=HIGH=右声道）。AI 编造的 datasheet 内容不存在。

**真正根因**：L/R=3.3V（右声道模式）+ `slot_mask = I2S_STD_SLOT_LEFT`（只读左声道）→ 左声道静音 → data 恒为 0。`ws_inv = true` 歪打正着的作用只是把读取目标从物理左声道换成了物理右声道，而非 INMP441 有什么特殊极性。

**教训**：
- AI 对具体芯片硬件参数（电平、时序、引脚定义）的判断可能**凭空编造**
- 硬件问题必须万用表/示波器实测，实测数据比 AI 的推测可靠一百倍
- AI 给的"解释"有时候是事后合理化——修好之后随便编一个理由来圆，不要因为修复生效就相信它的归因
- 质疑 AI 的结论并自己查资料验证，是正确使用 AI 的第一步

---

# 使用 AI 开发嵌入式的经验总结

## 关于信任

| 可以信 AI 的 | 不能信 AI 的 |
|-------------|-------------|
| 解释崩溃 backtrace | 具体芯片引脚的默认电平 |
| 写重复性代码（UI 绘图、JSON 格式化） | 说"数据手册写的是 xxx"（它可能在编造） |
| 推算 FFT 参数（fs、N、Δf） | 断言某个驱动 API 的行为（版本不同行为不同） |
| 生成项目骨架和文档 | 硬件纠错——万用表/示波器才是权威 |
| FreeRTOS 任务优先级规划 | 声称某个 bug 的根因，尤其修了 3 次还不对的时候 |

## 关于工作模式

| 模式 | 适用场景 |
|------|---------|
| **Plan 模式** | 讨论方案、设计架构、分析问题根因——此时绝不能动手写代码 |
| **Build 模式** | 方案确认后实施——避免边想边改导致混乱 |

本次开发中多次在两种模式间切换，这在复杂问题时非常必要：先 Plan 分析、确认方向、再 Build 执行、验证、发现问题切回 Plan 重新分析。

## 关于排查思路

| 现象 | 错误做法 | 正确做法 |
|------|---------|---------|
| 同一个问题修了 3 次还没好 | 继续在同一个方向微调参数 | **推翻当前假设**，回到更底层的原理想 |
| data 线恒为 0 | 反复改 I2S 配置参数 | 用万用表测 L/R、WS 实际电平，确定数据到底在哪 |
| 频谱全满无尖峰 | 改对数压缩、改阈值、改归一化 | 先确认 I2S 输出的 PCM 数据本身是否正确 |
| FFT 测不准 | 反复调 HPS 参数 | 用已知频率（如模拟器）验证 FFT 算法本身是否工作正常 |

## 关于代码

| 做法 | 原因 |
|------|------|
| AI 改完后 `git diff` 逐行看 | 理解每行改了什么，不要盲跑 |
| 大缓冲区不要放栈上 | 栈溢出不报错，只随机崩溃——这是本次开发花了最久才定位的坑 |
| 用真实数据测试，不要只靠模拟 | 模拟器跑通的代码，上真硬件后可能存在 I2S 时序、槽宽、ws_width 等问题 |
| 打印中间值（raw 样本、RMS、置信度） | 看不到数据就没法定位，串口日志是嵌入式最重要的调试工具 |

---

## 15. SPI 刷屏失败 + TG1WDT 复位：SPI 与 I2S 的 GDMA 冲突

**现象**：I2S 麦克风启动前 SPI 正常（splash 画面能显示），I2S 启动后 `lcd_st7789_flush()` 报错：

```
E (7021) lcd_panel.io.spi: panel_io_spi_tx_color(387): spi transmit (queue) color failed
```

多次 SPI 失败后，Core 1 上的任务长时间无法完成，TG1 硬件看门狗超时复位：

```
rst:0x8 (TG1WDT_SYS_RST)
W (41) boot.esp32s3: PRO CPU has been reset by WDT.
W (46) boot.esp32s3: APP CPU has been reset by WDT.
```

**根因**：ESP32-S3 只有一个 GDMA 控制器，SPI 和 I2S 都走 GDMA。`SPI_DMA_CH_AUTO` 让驱动自动分配 DMA 通道，I2S 启动后独占 GDMA，SPI 端分配的通道要么被抢要么冲突，DMA 传输永远无法完成，SPI transaction queue 积压。

**解决办法**：SPI 改用 `SPI3_HOST` 替代 `SPI2_HOST`，避免 GDMA 资源冲突。TG1WDT 复位的主要原因是 USB 前面板供电不足（详见 #16），换机箱后面板 USB 3.0 口后解决。

---

## 16. USB 供电不足导致 WDT 复位和屏幕亮度闪烁

**现象**：
1. 系统上电后频繁 TG1WDT 复位，复位间隔数秒不等
2. LCD 背光亮度持续波动闪烁
3. 机箱前面板 USB 口问题尤为严重，后面板有所改善

**排查过程**：逐步注释 WiFi (`web_ui_init`)、LCD 刷屏 (`lcd_ui_update`)、Web 推送 (`web_ui_update`)，仅保留 I2S 采集 + FFT 运算，背光仍闪烁。此时代码层面已无任何可能影响背光的操作（GPIO14 初始化后始终 HIGH），确认问题在硬件供电。

**根因**：ESP32-S3 + ST7789 LCD + INMP441 + PSRAM 同时工作时总电流较大。USB 线质量、电脑 USB 口供电能力、开发板 3.3V LDO 的瞬态响应共同决定电源稳定性。电压瞬间跌落时，LCD 背光 LED 的驱动电流跟随下降，表现为亮度闪烁。

**当前状态**：换到机箱后面板 USB 3.0 口后不复位，但亮度仍轻微波动。根本解决需要硬件层面改进（独立供电、加电容等），暂搁置。

**解决办法（硬件层面，待实施）**：
1. 用短粗 USB-C 数据线（线阻小）
2. 在 LCD 背光引脚与 GND 间并联 100μF 电解电容，滤除瞬态跌落
3. 使用带外部供电的 USB Hub
4. 开发板改用 5V 直流电源适配器而非 USB

---

## 17. 频谱尖峰矮且密集、显示区域峰值不突出

**现象**：LCD 频谱图上尖峰始终很矮，不到纵轴一半，且"矮峰"非常密集，接近连续谱，难以辨认频率。

**根因**（三个叠加）：

1. **PCM 归一化硬编码 32768**：信号小时（轻拨弦 PCM 峰值只有 ±2000），除以 32768 后浮点值全程在 ±0.06，FFT 输出整体偏低，噪声和信号混在一起。

2. **disp_max 包含不可见低频**：频谱显示范围是 50~400Hz，但归一化分母 `disp_max` 从 bin 0 开始算。电源噪声、桌子振动等低频干扰（<50Hz）幅度可能远超可见范围内的真实频率峰值，做分母时将所有可见 bin 压扁。

3. **线性幅度谱**：`mag/norm` 线性映射，0.1 和 0.5 的比例在屏幕上区分度不够。

**解决办法**（v1.1）：

1. PCM 归一化改为**动态峰值**：`/32768` → `/pcm_max`，归一化后总是 [-1, 1]
2. `disp_max` 搜索范围改为 **bin 51 起**（50Hz），与显示范围对齐
3. 改为**功率谱**：`(mag/norm)²`，0.5→0.25 基本保留，0.1→0.01 自动压死噪声
4. 新增 `NORM_MARGIN 1.2f` 宏，峰值留 20% 呼吸空间

---


