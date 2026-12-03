# ESP32-P4 USB 副屏 · 制作与实板补充记录

## 嘉立创进度截图摘录

项目方提供的截图标题包含 ESP32P4 开发板测试。以下时间按截图原文摘录。报告页面随附[嘉立创进度原图](../../assets/pcb-order-progress.png)。

| 进度 | 时间 |
| --- | --- |
| PCB 下单 | 2026-11-26 09:18:34 |
| SMT 下单 | 2026-11-26 09:54:11 |
| PCB 树脂塞孔工序 | 2026-11-27 15:31:28 |
| 底层贴片进度完成 | 2026-11-30 16:36:33 |
| 顶层贴片进度完成 | 2026-11-30 16:39:53 |
| PCB 与 SMT 发货 | 2026-11-30 19:38:15 |

## 实物交叉核对

现场照片包括顶面、底面特写和[显示宣传画面的点亮实拍](../../assets/board-powered.jpg)。顶面可见 USB-C、两只 FPC、UART 和 5 V 辅助供电插座、BOOT 按键。底面可见 Flash U2、RST（SW1）以及 R7、R8、R9。对照原生 PCB 读回记录，最终六层工程的 SW1 和 R9 位于底面，与实物可见位置一致。订单进度截图不含上传生产包哈希，板内铜层和精确生产包对应关系仍缺直接证据。

## 点亮与两种显示模式

- 项目方在协作中确认首板点亮，并跑通 Windows USB 扩展桌面与 Pix 状态屏共存。项目兼容记录的实板环境为 Windows 10 x64 22H2，800 × 1280 竖屏。
- 现场照片可见立创泰山派10.1 英寸 MIPI 屏上显示宣传画面。状态屏、扩展桌面和两种模式切换的结果由项目方确认，固件实现可按下列代码核对。
- 同一个 USB 复合设备承载两条链路。MI_00 配合匹配的显示驱动接收 Windows 扩展桌面，MI_01 通过 WinUSB 接收 Pix Studio 主题。面板按当前显示来源输出，状态屏释放显示或超时后可恢复缓存的桌面画面。

固件提交 cf9c0475a1117697e3b33acd56bdcca77fd2096d。

- [USB 复合设备描述符](https://github.com/BitBrow/pix-esp32-p4/blob/cf9c0475a1117697e3b33acd56bdcca77fd2096d/firmware/main/usb_descriptors.c)
- [数据接收与画面切换](https://github.com/BitBrow/pix-esp32-p4/blob/cf9c0475a1117697e3b33acd56bdcca77fd2096d/firmware/main/usb_stream.c)
- [固件项目兼容记录](pix-compatibility.md)
