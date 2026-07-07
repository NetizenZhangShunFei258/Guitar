# ESP32-S3 吉他调音器

## 硬件

| 组件 | 型号 |
|------|------|
| MCU | ESP32-S3 (需带 PSRAM, ≥8MB Flash) |
| 显示屏 | ST7789 240×240 SPI |
| 麦克风 | INMP441 MEMS I2S |

### 接线

**LCD → ESP32**

| LCD | GPIO |
|-----|------|
| SCL | 9 |
| SDA | 10 |
| RES | 11 |
| DC  | 12 |
| CS  | 13 |
| BLK | 14 |

**INMP441 → ESP32**

| 引脚 | GPIO |
|------|------|
| SD  | 4 |
| SCK | 5 |
| WS  | 6 |
| L/R | 3.3V |
| VDD | 3.3V |
| GND | GND |

## 构建

ESP-IDF v5.1.2

```bash
idf.py set-target esp32s3
idf.py build
idf.py -p COMx flash
```

构建前需确保 `sdkconfig` 中 SPI RAM (PSRAM) 已启用, 否则 FFT 缓冲区分配失败。

首次构建后若需修改 GPIO 或采样参数, 只改源码即可, 无需重跑 `set-target`。若编译报组件找不到, 先 `rm -rf build` 再重新 build。

## 可调参数

### 采样与 FFT

| 参数 | 位置 | 默认值 | 说明 |
|------|------|--------|------|
| 采样率 | `i2s_mic.c` `sample_rate` | 16000 | 降低可提高频率分辨率但缩小有效带宽 |
| FFT 点数 | `fft_engine.h` `FFT_SIZE` | 16384 | 和 FFT_MAG_USED 同步改 |
| 显示 bin 数 | `fft_engine.h` `FFT_MAG_USED` | 512 | 对应 0-500Hz |

### 频谱显示

| 参数 | 位置 | 默认值 | 说明 |
|------|------|--------|------|
| 频率范围 | `lcd_ui.c` `FREQ_MIN/MAX` | 50/400 Hz | 吉他基频范围 |
| 归一化余量 | `fft_engine.c` `NORM_MARGIN` | 1.0f | >1 时尖峰不满屏, <1 时允许溢出 |

### HPS 识别

| 参数 | 位置 | 默认值 | 说明 |
|------|------|--------|------|
| 搜索起点 | `fft_engine.c` `hps_find_peak` | 70Hz | 滤工频干扰, 国内 50Hz, 美日 60Hz |
| 谐波修正容差 | `fft_engine.c` `8.0f` | 8Hz | 谐波比基频强时修正的匹配阈值 |

### 任务栈

| 参数 | 位置 | 默认值 | 说明 |
|------|------|--------|------|
| i2s_cap 栈 | `i2s_mic.c` `xTaskCreate` | 16KB | FFT 调用链深, 低于 10KB 危险 |
| httpd 栈 | `web_ui.c` `xTaskCreate` | 10KB | 响应缓冲区已 static, 不再吃栈 |
| sse 栈 | `web_ui.c` `xTaskCreate` | 8KB | SSE 每连接一个, 多连接需调大 |

### WiFi

| 参数 | 位置 | 默认值 | 说明 |
|------|------|--------|------|
| SSID | `web_ui.c` `WIFI_AP_SSID` | GuitarTuner | 手机搜到的热点名 |
| 密码 | `web_ui.c` `WIFI_AP_PASS` | 12345678 | 不加密设为 `""` |
| IP | `web_ui.c` `s_ip` | 192.168.4.1 | 浏览器访问地址 |

### 麦克风模拟器

替换 `main.c` 中 I2S 初始化部分为：

```c
mic_sim_init(110.0f);     // 目标频率
mic_sim_register_callback(audio_callback, NULL);
mic_sim_start();
```

可在无硬件时验证 FFT 算法, 已知频率应精确匹配。

## 已知问题

- LCD 背光在 WiFi 活动时有轻微亮度波动, 属供电纹波, 不影响功能
