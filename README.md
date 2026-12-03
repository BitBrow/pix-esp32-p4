# Pix · ESP32-P4 固件

此仓库维护 Pix 10.1 英寸 USB 副屏的 ESP32-P4 固件。Windows 上位机和主题编辑器见 [Pix Studio](https://github.com/BitBrow/pix-studio)。

[图文项目说明](https://bitbrow.github.io/pix-esp32-p4/) · [立创开源硬件工程](https://oshwhub.com/li-chuang-kai-fa-ban/project_tboybngb)

| 目录 | 用途 |
| --- | --- |
| `firmware/` | Windows 扩展桌面与 WinUSB 状态屏的主固件 |
| `examples/panel-bringup/` | 屏幕、MIPI DSI、背光和彩条测试 |
| `examples/uart-smoke/` | 芯片烧录和 UART0 心跳测试 |
| `tools/` | 构建与 Windows 板端帧计数测试 |
| `docs/` | 接线、构建、烧录和版本验证 |

## 从源码构建

使用 Linux 和 ESP-IDF 提交 `08e0d30a74ad0bfd5a34933142b80f45619ee410`。安装并加载该版本的 ESP32-P4 工具链后，在仓库根目录执行：

```bash
idf.py -C firmware build
```

应用镜像生成在 `firmware/build/pix_esp32_p4.bin`。首次写入整套镜像与后续升级都以本次构建的地址表为准。详见 [构建与烧录](docs/build-and-flash.md)、[板卡连接](docs/board.md) 和 [兼容性](docs/compatibility.md)。

[源码与第三方授权记录](docs/licensing.md)
