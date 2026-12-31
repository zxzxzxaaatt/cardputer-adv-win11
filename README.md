# Cardputer ADV · Windows 11 风格桌面固件

为 **M5Stack Cardputer ADV**（ESP32-S3FN8，8MB Flash，无 PSRAM，240×135 横屏，TCA8418 物理键盘）制作的 **Windows 11 风格键盘优先桌面固件**。全部界面用 LVGL 矢量绘制与极简图标实现，不依赖高清系统截图。

> 状态：立项 / 设计冻结（M0 骨架开发中）。与小智语音固件相互独立；硬件驱动层复用已在本机验证过的键盘、LCD、SD、WiFi、电池代码。

## 特性（规划）

- 居中任务栏、开始菜单、搜索、快速设置、通知中心、锁屏、圆角与亚克力质感。
- 全键盘操作：Tab/方向键移动焦点，Enter 激活，Esc 返回，Ctrl+Esc/Ctrl+T 打开开始菜单，Ctrl+W 配网。
- MVP 应用：时钟、设置（亮度/音量/WiFi/电池/关于）、文件管理、计算器、备忘录。
- 矢量图标与精简中文字库，控制 Flash 体积；不内嵌微软专有素材。

## 文档

- 完整设计与里程碑：[`docs/DESIGN.md`](docs/DESIGN.md)

## 构建与烧录

- ESP-IDF release-v6.1 + LVGL 9.2，GitHub Actions 云端编译并发布 bin。
- M5Launcher 烧录地址 **0x10000**；官方 8MB 分区表 ota_0 为 **0x20000**。

## 路线图

M0 工程骨架+锁屏/桌面/任务栏 → M1 开始菜单/窗口/快速设置 → M2 设置+文件 → M3 计算器+备忘录 → M4 打磨与 Release。

## 许可

个人学习/兼容用途；第三方组件遵循各自许可证。Windows 11 名称与视觉语言版权归 Microsoft 所有，本项目不含其专有代码、图片或字体。
