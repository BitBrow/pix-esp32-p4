# 构建与烧录

准备 ESP-IDF 提交 `08e0d30a74ad0bfd5a34933142b80f45619ee410`。在其根目录运行 `./install.sh esp32p4`，并在构建终端加载 `export.sh`。回到本仓库，`bash tools/build.sh` 构建主固件与两个示例。

主固件的 `sdkconfig` 和组件锁定文件以仓库中的版本为准。TinyUSB 固定为 `0.21.0~2`。构建生成的 `flash_args` 提供引导程序、分区表与应用的实际地址。

Windows 可从 Samba 或本地复制目录读取完整构建产物。先进入 `firmware/build`，选择本机对应的 UART 端口：

```powershell
$port = 'COM12'
python -m esptool --chip esp32p4 --port $port --baud 460800 --before no-reset --after no-reset write-flash '@flash_args'
```

写入完成后按 RESET。UART0 日志为 115200 8N1。安装匹配的 Windows 显示驱动后，可用 [运动测试](../tools/motion_benchmark.py) 读取提交帧数，运行时请传入实际端口。
