<!-- en-overview-added -->
> **English Overview** · *Full Chinese documentation is preserved below.*

# stackchan-bianlian

Sichuan Opera face-changing (*Bian Lian*) interactive firmware for **StackChan (ESP32-S3)**.

- **Hardware / Platform**: StackChan (ESP32-S3)
- **Author**: [Hebian (`wwhebian-sudo`)](https://github.com/wwhebian-sudo)

---

# StackChan 川剧变脸 v1.0.0

给 M5Stack StackChan（CoreS3 / ESP32-S3）写的川剧变脸固件：16 张程序化绘制脸谱、闪白/金扇横扫/抖屏变脸过渡、甩头亮相、12 颗 RGB 随脸谱变色、屏幕/机身触摸/滑动/A 键交互、电子锣鼓音效，约 25fps。

## 硬件
- M5Stack StackChan（CoreS3，16MB Flash）

## 编译与烧录
PlatformIO 6.x，库需自行安装 `M5Unified`、`M5GFX`、`M5StackChan`（或放到工程 `lib/`）：

```bash
pio run -t upload --upload-port COM9
```

## 调试串口命令
`P` 回传画布 RGB565 抽样、`d` 打 ASCII 灰度图、`h` 读舵机角度、`n` 下一张、`a` 切自动。

## 许可
MIT，见 [LICENSE](LICENSE)。
