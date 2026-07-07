# 更新日志

## v1.1 — FFT 归一化优化 (2026-07-07)

### 改进
- **PCM 归一化改为动态峰值**：`/32768` 改为 `/pcm_max`，轻拨弦时频谱尖峰不再被压扁
- **显示范围归一化**：`disp_max` 只从 bin 51（50Hz）起算，低频强噪声不再压扁可见频谱
- **功率谱替代幅度谱**：`mag/norm` → `(mag/norm)²`，高峰保留、矮峰自动抑制
- **归一化余量宏**：`NORM_MARGIN 1.2f`，峰值留 20% 呼吸空间，方便调参

### 文件改动
- `main/core/fft_engine.c`，30 行

---

## v1.0 — 初版 (2026-07-06)

commit: `be4c68b`

### 功能
- INMP441 I2S 麦克风采集，16kHz / 16384 点
- 自研 Radix-2 DIT FFT + Hann 窗 + HPS 谐波积谱 + 相位插值
- 6 弦吉他标准调音 (E2 A2 D3 G3 B3 E4)，音分偏差计算
- ST7789 240×240 LCD 实时频谱显示
- WiFi AP 模式 + HTTP/SSE 网页实时监控
- 软件麦克风模拟器（无硬件时测试用）

### 已知问题
- httpd 任务栈溢出偶发复位（`char resp[8192]` 在栈上）
- SPI 与 I2S 的 DMA 冲突导致 LCD 刷屏失败
- USB 前面板供电不足导致 TG1WDT 复位
- LCD 背光亮度随 WiFi 活动轻微闪烁

---

## v1.0.1 — 稳定性修复 (2026-07-06)

### 修复：httpd 栈溢出
- **文件**：`main/app/web_ui.c`
- **改动**：`char resp[8192]` 从栈上局部变量改为 `static`，不再占用任务栈
- **效果**：httpd 任务不再栈溢出

### 修复：SPI/I2S 外设冲突导致 TG1WDT 复位
- **文件**：`main/hal/lcd_st7789.c`
- **改动**：LCD 从 `SPI2_HOST` 改为 `SPI3_HOST`，避免与 I2S 共用 GDMA 资源
- **效果**：SPI 传输错误减少

### 修复：USB 供电不足（硬件）
- **问题**：机箱前面板 USB 供电不稳，ESP32-S3 + LCD + WiFi + INMP441 同时工作时电压跌落，触发 brownout 或 WDT 复位
- **解决**：换到机箱后面板 USB 3.0 口（直连主板，供电更稳）
- **效果**：不复位，系统稳定运行

### 已知问题（未修复）
- LCD 背光仍有轻微亮度波动（WiFi 发射瞬间拉电流，USB 供电纹波导致）
- SPI 刷屏偶尔失败（`panel_io_spi_tx_color` queue 满），但不导致复位
