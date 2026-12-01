# 10.1 英寸板

| 接口 | 用途 |
| --- | --- |
| J101 | Type-C USB 数据接口。USB 供电工作取决于板上的 Type-C 电流通告检测 |
| J102 | 板上独立稳压 5 V 供电。1 脚 5 V，2 脚 GND。额定至少 1.5 A |
| J5 | UART0。1 脚 GND，2 脚 TX（GPIO37），3 脚 RX（GPIO38）。使用 3.3 V USB 转串口 |
| J201 | 31 针面板排线接口，断电插拔 |
| SW1 / SW2 | RESET / BOOT |

板上芯片为 ESP32-P4 rev. 3.x，外置 32 MB Flash。原生面板 800 × 1280，双通道 MIPI DSI。板级配置和背光细节见 `firmware/main/board_display.c`。

下载动作是按住 SW2，点按并松开 SW1，再松开 SW2。UART 烧录使用手动启动模式。写入后 BOOT 保持松开，点按 RESET 启动。
