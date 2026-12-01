# 兼容性

当前 Pix ESP32-P4 10.1 英寸板使用 `303A:2986` 复合设备。接口 0 沿用 Espressif 示例配套的间接显示链路，接口 1 使用 Windows 系统自带的 WinUSB。状态流通过 `P4DS` 能力响应报告 800 × 1280 及 750000 字节的 JPEG 帧容量。设备协议由上位机仓库 `pix-studio` 的 `docs/device-protocol.md` 维护。

Windows 10 22H2 已有实板验证。扩展桌面需匹配的显示驱动。若桌面指针和拖动都明显变慢，检查 J101 实际协商速度。高速链路为 480 Mbps、512 字节 Bulk 包，降到 12 Mbps 时会显著限制桌面帧率。 [Microsoft USB 连接信息](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/usbioctl/ns-usbioctl-_usb_node_connection_information_ex)
