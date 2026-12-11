# 串口链路协议（草案 v0.1）

板端（ESP32-C3）↔ PC 端的 USB 串口（USB-Serial-JTAG CDC）承载三种通道，
同时工作：网络、HID、控制。

## 帧格式

```
[CH: 1字节通道号] [COBS(payload)] 0x00
```

- **COBS** 编码：payload 中的 `0x00` 替换为「到下一个 0x00 的距离」字节，
  帧尾用 `0x00` 分隔。开销 ≤ 1/254，实现简单（板端/PC 端各 ~50 行）。
- 解码规则：复制 `code-1` 个数据字节后，若流未结束且 `code != 255`，插入一个
  虚拟 `0x00`；`code == 255` 表示后面紧跟下一个码字节（数据流继续，不插零）。
  板端与 PC 端必须实现同一对编解码规则（已通过 5000 组随机往返测试）。
- 通道号不编码（固定 1 字节），解析端按字节分流。
- 无校验位依赖：CDC 本身可靠；如需加固可后续给网络通道加 CRC（待定）。

## 通道

| CH | 名称 | 内容 |
|----|------|------|
| 0x01 | NET   | 原始以太网帧（TAP-Windows 是 L2 隧道，直接透传 Ethernet 帧） |
| 0x02 | HID   | 手柄状态上报 / 键鼠注入事件（后续 BLE 阶段实现） |
| 0x03 | CTRL  | 配置与状态：WiFi 凭据下发、版本握手、心跳 |

## 网络通道（v0.2 目标）

- 板端：lwIP STA 拿到家用路由器 IP → `LWIP_IP_FORWARD` + `esp_netif_napt_enable()`
  （IDF 内置 NAPT，无需手写 NAT）→ 串口侧 netif 收 TAP 帧并转发。
- 板端串口侧 netif：自定义 `netif`（add_if）或直接用 raw callback 收发的
  「虚拟网卡」，IP 固定 `10.0.0.1/24`，PC 端 TAP 配 `10.0.0.2/24`。
- PC 端：TAP-Windows Adapter V9 驱动 + 守护进程（读 COM 口 → COBS 解码 →
  写 TAP 句柄；反向同理），并配置路由/ DNS。
- 预期吞吐：CDC 实测 0.8–1.5 MB/s，扣掉开销约 5–8 Mbps。

## 控制通道（v0.2 目标）

- 文本行命令，`\n` 结尾（CTRL 通道内 payload 即 UTF-8 文本）。
- 命令示例：
  - `SCAN?` → 板端逐行回 `AP <ssid> <rssi> <ch>`，结束回 `END`
  - `WIFI <ssid> <pass>` → 板端写 NVS 并连接（凭据不落仓库、不落日志）
  - `STATUS?` → 板端回 `OK ip=... rssi=...`
  - `HELLO <ver>` → 版本握手
- 日志中**禁止**打印 WiFi 密码与设备 MAC。

## 配网 UX（小白友好）

PC 没有 WiFi 网卡，Windows 原生 WiFi 面板不可用。配网入口二选一（主 + 兜底）：

1. **PC 软件 WiFi 设置页**（主方案，Avalonia）：软件通过 CTRL 通道触发板端
   扫描 → 下拉框选 SSID → 输入密码 → 下发 `WIFI` 命令。未建隧道时仅靠
   串口即可工作（CTRL 通道不依赖 NET）。
2. **SoftAP 配网页面**（兜底，可选）：未配网时板子开热点 `ESP32-Bridge` +
   内置 HTTP 配网页（captive portal 风格），手机等设备浏览器输入密码。

串口 REPL 命令（`wifi/scan/status`）保留为开发调试用途，不作为用户入口。

## HID 通道（蓝牙阶段，占位）

- 板端作为 BLE Host 连接手柄/键盘/鼠标；
- 手柄：NimBLE HOGP，收到报告后封装为 `HID <type> <payload>` 发 PC；
- PC 端：ViGEmBus（Xbox 手柄）/ SendInput（键鼠）注入。

## 待定问题

- 串口无硬件流控时的背压策略（溢出丢帧 or 限速）。
- CDC 实际可用波特率（USB-Serial-JTAG 不受波特率限制，取驱动最大档）。
- TAP 驱动分发方式（随 PC 端安装器 or 用户自装 OpenVPN TAP）。
