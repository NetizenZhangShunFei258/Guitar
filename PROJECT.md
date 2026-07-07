# ESP32-S3 吉他调音器

I2S MEMS 麦克风采集 → 16384 点 FFT → ST7789 LCD 频谱显示 + WiFi 网页调音界面。

## 硬件

ESP32-S3 (240MHz, 8MB PSRAM) + INMP441 + ST7789 240×240

## 数据流

```
INMP441 → I2S → DMA → capture_task(Core1) → audio_callback
                                                ├→ fft_engine_process
                                                ├→ tuner_process
                                                ├→ lcd_ui_update (LCD)
                                                └→ web_ui_update (HTTP SSE)
```

## FFT 处理链

加窗 → FFT → 幅度谱 → HPS 谐波积谱 → 相位插值 → 谐波修正 → 置信度门控

16384 点 Radix-2 DIT, 不依赖三方 DSP 库。经 HPS + 相位插值后频率精度 ~0.1Hz。

## FreeRTOS 双核分工

- Core0: WiFi 协议栈 + HTTP 服务
- Core1: I2S 音频采集 + FFT 运算

避免 15ms FFT 抢占 Core0 导致 WiFi 信标丢失。

## 任务参数

| 任务 | 栈 | 优先级 | Core |
|------|-----|--------|------|
| WiFi 协议栈 | 6656 | 23 | 0 |
| httpd | 10KB | 5 | 0 |
| i2s_cap (采集+FFT) | 16KB | 6 | 1 |
| mic_sim (模拟器) | 16KB | 5 | 1 |

## 已知问题

- I2S 采样时钟约 12% 频率偏置 (FFT 算法经模拟器验证准确)
- USB 前面板供电不足触发 WDT 复位, 插后面板或 DC 口解决
- LCD 背光轻微波动, 供电纹波导致
