# esp32c3-pc-bridge

把一块 **ESP32-C3** 变成没有 WiFi / 蓝牙的 PC 的「USB 桥」：

- **WiFi 上网**：板子连 WiFi 路由器，把 PC 的流量通过 USB 串口转发（板端 lwIP 路由 + NAT，PC 端用 TAP 虚拟网卡接收），实现「假装是个网卡」。
- **蓝牙 HID**：板子作为 BLE Host 连接游戏手柄 / 键盘 / 鼠标，PC 端通过虚拟输入设备转交（Windows 侧使用 ViGEmBus / SendInput）。

两个功能共用同一条 USB 串口链路（帧封装 + 通道复用），可同时工作。

## 状态

进行中。顺序：**先 WiFi，后蓝牙**。

- [x] 板端固件 v0.2：WiFi STA + 串口 TAP 隧道（COBS 帧）+ lwIP NAPT
- [x] PC 端 v0.1：Avalonia 配网界面（串口连接 / WiFi 扫描 / 密码下发 / 日志）
- [ ] PC 端隧道：TAP 适配器 + 串口桥接 + 路由配置
- [ ] BLE HID Host：Xbox Series 手柄（NimBLE HOGP）
- [ ] 键盘 / 鼠标 HID Host
- [ ] 状态显示（WS2812 / SSD1306）

## 目录

```
firmware/   ESP-IDF 板端固件（目标芯片 ESP32-C3）
pc/         Windows PC 端程序（.NET + Avalonia UI；核心逻辑跨平台，暂不做 Linux）
docs/       设计笔记、协议说明
```

## 固件构建（需要 ESP-IDF v5.5+）

```sh
cd firmware
idf.py build
idf.py -p <串口号> flash monitor
```

首次使用通过 PC 端软件配网（凭据存板端 NVS，不进仓库、不进日志）。
串口控制台命令（`wifi <ssid> <password>` / `scan` / `status`）保留作开发调试。

## PC 端构建（.NET 8 SDK）

```sh
cd pc
dotnet build Bridge.sln -c Release
# 运行配网界面
dotnet run --project src/Bridge.App -c Release
```

- `src/Bridge.Core`：跨平台核心（COBS 编解码、串口链路、CTRL 协议）。
- `src/Bridge.App`：Avalonia 界面（Windows 先行，结构为 Linux 移植留空间）。

## 隐私说明

- WiFi SSID / 密码 **不进仓库**，通过串口配置命令或 NVS 写入板子。
- 不提交设备 MAC、个人路径、日志等敏感信息。

## 许可

[Apache-2.0](LICENSE)