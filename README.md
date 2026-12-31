# Cardputer ADV · Windows 11 风格桌面固件

为 **M5Stack Cardputer ADV**（ESP32-S3FN8，8 MB Flash，OCT PSRAM，240×135 横屏 ST7789V2，TCA8418 物理键盘）制作的 **Windows 11 风格、键盘优先的独立桌面固件**。

> 状态：**M0 可编译基线**。开机画面、桌面、任务栏、开始菜单、运行框、终端骨架与全局快捷键已落地；WiFi/SNTP、中文字体子集、SD 卡文件浏览器、计算器/备忘录等在后续里程碑。

本项目与小智语音固件完全独立：不包含语音、协议、AI 聊天等重依赖，硬件驱动层复用已在真机验证过的 TCA8418 键盘、ST7789 显示与 I2C 配置。

## 烧录

GitHub Actions 每次推送到 `main` 自动编译，并发布到 Release `win11-m0`：

- **`win11-flash.bin`**：整包镜像（bootloader + 分区表 + app），用 M5Burner / esptool 烧到 **`0x0`**。
- **`win11-app.bin`**：仅应用，烧到 **`0x20000`**（`ota_0`）。

```bash
esptool.py --chip esp32s3 --port /dev/ttyACM0 --baud 921600 \
  write_flash 0x0 win11-flash.bin

esptool.py --chip esp32s3 --port /dev/ttyACM0 --baud 921600 \
  write_flash 0x20000 win11-app.bin
```

## 开机画面

1. 黑底 **ASUS** 矢量字标（含分隔线）。
2. Windows 四格徽标。
3. 蓝色 **Welcome** 转圈界面。
4. 进入蓝色波纹桌面。

ASUS 字标与 Windows 徽标均为 LVGL 矢量绘制，不内嵌图片资源，以节省 Flash/RAM。

## 快捷键

| 操作 | 按键 |
| --- | --- |
| 开始菜单（Win 键） | **OPT 短按**（<400ms） |
| 运行对话框（Win+R） | **OPT+R**，输入 `cmd` 回车 |
| 切换三个固定应用 | **Ctrl+1 / Ctrl+2 / Ctrl+3** |
| 循环切换窗口 | **Alt+Tab** |
| 最小化 | **Ctrl+↓** |
| 关闭 | **Alt+F4**（Fn 层），当前暂用 **Ctrl+Q** |
| 回到桌面 | **GO（GPIO0）** |
| 关闭浮层/清输入 | **Esc** |

任务栏固定：`>_` 终端、`DIR` 文件、`SET` 设置；运行中显示指示条。

## 终端命令

`help`、`clear`/`cls`、`echo <text>`、`date`（UTC+8）、`mem`（堆内存）、`ver`。

## 时间

已设置 `TZ=CST-8` 并 `tzset()`，按 UTC+8 显示；WiFi/SNTP 对时在 M1 接入，未同步前显示 `--:--`。

## 内存与体积

- 静态 Flash/`.data`/`.bss`：Actions 的 `idf.py size` 与 `size.txt`。
- 运行时堆：终端 `mem` 或启动日志读取 `free`/`minimum`。
- 显示为 20 行条带缓冲（约 9.6 KB 内部 DMA RAM），单缓冲；无大图。

## 工程结构

```
main/app_main.cc
main/bsp/  bsp_display, bsp_keyboard, tca8418, i2c_device, config
main/ui/   ui_shell.cc
partitions/8m.csv
.github/workflows/build-win11.yml
```

所有 LVGL 操作在 LVGL 任务执行：键盘回调与 GO 只投递 FreeRTOS 队列，由 10ms 定时器排空。

## 路线图

- **M0（当前）**：开机画面、桌面/任务栏/开始/运行、终端骨架、快捷键、GO。
- **M1**：WiFi 配网 + SNTP、中文子集字体与拼音。
- **M2**：SD 卡文件/文本、设置页、计算器、备忘录。
- **M3**：窗口拖动/最大化、更多应用、OTA。
