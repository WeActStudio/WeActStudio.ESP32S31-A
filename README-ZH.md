[English Version](./README.md)

![WeAct ESP32-S31-A 核心板 3D 顶视图](Images/3D_ESP32S31-A_TOP_480.png)

# WeAct ESP32-S31-A 核心板（ESP32-S31-WROOM-3）

**主控模组**：乐鑫 ESP32-S31-WROOM-3（双核 32 位 RISC-V，320 MHz，Wi-Fi 6 + 蓝牙 5.4 + 802.15.4）

**板卡版本**：V1.0（原理图 V1.0）

**特色**：一颗模组同时支持 Wi-Fi 6 / BLE / Zigbee / Thread；两路独立 USB-C（USB-Serial/JTAG 一根线即可烧录，USB OTG 2.0 高速口）；4 线 SDIO microSD；可寻址 RGB 灯

---

## 1. 项目简介

ESP32-S31-A 是乐鑫 ESP32-S31 系列的核心板。模组内置双核 32 位 RISC-V 芯片，最高主频 320 MHz，集成 2.4 GHz Wi-Fi 6、蓝牙 5.4（含 LE Audio 与 Classic BR/EDR）以及 IEEE 802.15.4（Thread / Zigbee），并提供千兆以太网 MAC、USB OTG 2.0 High-Speed、DVP 摄像头与 LCD 接口等外设资源。

核心板把模组的功能引脚按 2.54 mm 间距全部引出，并把上手前必备的外设都做在板上：两路 USB-C（其中一路是芯片内置的 USB-Serial/JTAG，无需 USB 转串口芯片）、走专用 SDIO 的 microSD 卡座、WS2812 全彩灯、BOOT / RESET / KEY 三个按键，以及 5 V 转 3.3 V 的 1.5 A 同步降压电路。一根 USB-C 线即可完成供电、烧录与调试，也可作为最小系统板直接焊到用户底板上。

完整的引脚定义、电源树、电气特性与机械尺寸见数据手册：**[中文版](Doc/ESP32S31-A%20核心板数据手册.docx)** / **[英文版](Doc/ESP32S31-A%20Core%20Board%20Datasheet.docx)**。

---

## 2. 核心硬件参数

| 项目       | 规格                                                                                                |
| -------- | ------------------------------------------------------------------------------------------------- |
| 模组       | **ESP32-S31-WROOM-3**，22.0 × 30.0 × 3.5 mm，板载 PCB 天线，99 引脚（含 EPAD）                                |
| 芯片       | ESP32-S31，双核 32 位 RISC-V，最高 **320 MHz**，含 ULP-RISC-V 协处理器                                         |
| 存储       | 片内 320 KB ROM、512 KB SRAM、32 KB LP SRAM；模组内置 Quad SPI Flash（8/16/32 MB 可选）与 16 MB Octal SPI PSRAM |
| Wi-Fi    | 2.4 GHz，1T1R，IEEE 802.11b/g/n/ax（Wi-Fi 6），20/40 MHz，OFDMA / MU-MIMO / TWT，最高 150 Mbps             |
| 蓝牙       | 蓝牙 5.4（LE Audio、Mesh）与蓝牙经典（BR/EDR）                                                                |
| 802.15.4 | Thread 1.4、Zigbee 3.0、Matter                                                                      |
| 供电       | USB-C 5 V → 肖特基汇流 → +5 V → 同步降压 1.5 A → 3.3 V                                                     |
| USB 接口   | 2 路 Type-C：**USB@FS** = USB-Serial/JTAG（烧录 + 日志，免驱），**USB@HS** = USB OTG 2.0 High-Speed           |
| 存储接口     | microSD 卡座 TF-001B                                                                                |
| 按键       | SW1 = **BOOT → IO61**、SW2 = **RESET → EN**、SW3 = **KEY → IO43**（均为低电平按下）                          |
| 指示灯      | WS2812 可寻址 RGB，数据 **IO42**（经 Q1 电平转换）；红色电源指示灯                                                     |
| 排针       | **H1** 2×10（IO0–IO19）、**H2** 2×15（22 路 GPIO + 3V3/GND/5V）、**H3** 2×3（5V/GND/EN/IO61/RX0/TX0）      |
| 串口       | UART0：TX = **GPIO58**、RX = **GPIO59**（在 H3 上）                                                     |
| SDIO 引脚  | CLK = GPIO24、CMD = GPIO25、D0–D3 = GPIO20–GPIO23、固定 IOMUX                                          |
| 整板尺寸     | 约 40 × 55.7 mm，1.6 mm FR-4，2.54 mm 间距                                                             |

---

## 3. 开发环境支持

- **框架**：支持 ESP32-S31 的 ESP-IDF；用 `idf.py set-target esp32s31` 切换目标
- **烧录**：使用 **USB@FS** 口——芯片内置 USB Serial/JTAG 会枚举成串口，`idf.py -p <PORT> flash monitor` 无需按键、无需外接下载器
- **串口**：H3 上的 UART0，**115200-8N1**；也可直接用 USB Serial/JTAG 口
- **手动下载**：按住 BOOT → 点一下 RESET → 松开 BOOT（仅在 H3 接普通 USB-TTL 模块时需要）
- **Arduino / 其他框架**：待工具链支持 ESP32-S31 后即可使用，板卡本身无需特殊配置

---

## 4. 示例工程一览

| 工程                        | 内容                                                                         | 主要外设                  |
| ------------------------- | -------------------------------------------------------------------------- | --------------------- |
| `Software/01_WS2812_TEST` | WS2812 灯带：平时彩虹流动，按 KEY 切到下一个固定色（红 → 橙 → 黄 → 绿 → 青 → 蓝 → 紫）并保持 3 秒，到时自动恢复流动 | RMT + IO42/IO43       |
| `Software/02_UART_TEST`   | UART0 每 500 ms 打印 `WeAct Test`；串口收到任意数据，灯带切换一种颜色                           | UART0 + WS2812        |
| `Software/03_SD_TEST`     | SD 全链路：挂载 FATFS、打印卡信息、列出根目录并显示文件内容、4 MB 顺序读写逐字节校验、小文件测试、吞吐统计               | SDMMC 4 线 + FATFS     |
| `Software/04_TEST_DEMO`   | 产线自检：上电自动跑 SD 卡检测，灯带报结果——蓝色 = 测试中，**彩虹流动 = 通过**，**红色常亮 = 失败**；按 KEY 重测     | SDMMC + WS2812 + IO43 |

---

## 5. 快速上手

1. **安装** 支持 ESP32-S31 的 ESP-IDF，打开 ESP-IDF 终端。
2. **编译**：`idf.py -C Software/02_UART_TEST build`。工程内已带 `sdkconfig`，**不要再 `set-target`**（会 fullclean 重编全部目标）；只有换新目标时才需要 `idf.py -C Software/02_UART_TEST set-target esp32s31`。
3. **烧录**：USB-C 线插 **USB@FS**，执行 `idf.py -C Software/02_UART_TEST -p COMx flash monitor`。
4. **观察**：上电灯带变红，串口每秒两次打印 `WeAct Test`；在 monitor 里随便敲几个字符，灯带就会换色。

> 首次点板请用 **USB@FS**。USB@HS 要等固件里跑起 USB OTG 之后才会枚举。

---

## 6. 功能亮点

- **一根线搞定**：USB-Serial/JTAG 口同时承担供电、烧录与日志，不需要 CH340 / CP210x
- **两路独立 USB-C**：USB@HS 是真正的 USB 2.0 高速 OTG 口，可做 U 盘、HID、摄像头类实验
- **多协议并发**：Wi-Fi 6、BLE 5.4、802.15.4 可同时工作，适合做 Thread/Zigbee 边界路由或 Matter 桥
- **4 线 SDIO 存储**：TF 卡座走模组专用 SDIO 而非 SPI
- **引脚全引出**：44 路 GPIO 可达——42 路在排针上，IO60 在测试点 T1，IO61 在 H3
- **供电灵活**：两路 USB-C 任选其一、排针 5 V 输入、或直接 3.3 V 供电

---

## 7. 仓库结构

| 路径                | 内容                                                                                                        |
| ----------------- | --------------------------------------------------------------------------------------------------------- |
| `Doc/`            | [中文数据手册](Doc/ESP32S31-A%20核心板数据手册.docx)、[英文数据手册](Doc/ESP32S31-A%20Core%20Board%20Datasheet.docx)、HTML 源文件 |
| `Doc/Datasheets/` | 乐鑫官方文档：ESP32-S31 芯片规格书、技术参考手册、硬件设计指南、WROOM-3 模组规格书、勘误表（英文版在 `en/`）                                        |
| `Hardware/`       | [原理图 SCH\_ESP32S31-A.pdf](Hardware/SCH_ESP32S31-A.pdf)（V1.0）                                              |
| `Software/`       | 4 个 ESP-IDF 工程：`01_WS2812_TEST`、`02_UART_TEST`、`03_SD_TEST`、`04_TEST_DEMO`，各带说明文档与合并固件                    |
| `Images/`         | [3D 渲染图](Images/3D_ESP32S31-A_TOP.png)                                                                    |

---

## 8. 硬件与设计说明

- **BOOT 引脚**：下载按键拉低的是 **IO61**。IO0 引到 H1-4，它不是 BOOT 键，但复位时的 strapping 电平仍要注意。
- **切勿反灌 3V3**：H2 的 3V3 引脚是板上降压电路的输出。要在这里输入 3.3 V，必须先断开所有 5 V 电源。
- **5 V 引脚是双向的**：H2-27/29 与 H3-1 在 D1/D2 之后，既能对外供电，也能由外部 5 V 供电，且不会倒灌进 USB 口。
- **WS2812 需要 5 V**：只从 3V3 引脚供电时灯不会亮；此时 IO42 仍可正常翻转，但带的是没上电的负载。
- **无插拔检测**：卡座的 SW 引脚接地，固件看不到插卡事件，需轮询或按需挂载。
- **只做受电**：两路 Type-C 的 CC 均为 5.1 K 下拉，可被 PD 充电器供电，但不能向外设输出 5 V。
- **天线净空**：模组天线区域（含伸出板边的部分）下方及邻近不得放铜、电池或金属件。

---

## 9. 常见问题

**`idf.py flash` 连不上？** 确认线插在 **USB@FS** 而不是 USB@HS，且不是只能充电的线。USB@FS 是芯片自带的 USB Serial/JTAG，Windows 10/11 下无需装驱动。

**复位后串口消失？** 部分 USB HUB 在复位瞬间会掉设备。直连电脑或换带供电的 HUB。

**SD 卡挂载失败？** 确认卡是 FAT32/exFAT，六根 SDIO 线接在 GPIO20–25，且总线位宽与实际接线一致（只接 3 根线时把 `SD_BUS_WIDTH` 改成 1）。杜邦线较长时必须外加 10 K 上拉。

**串口乱码？** UART0 为 **115200-8N1**；检查 TX/RX 是否交叉（模块 TX → H3-5/RX0）、是否共地。

**灯带不亮？** WS2812 由 +5 V 供电，请用 USB 供电而不是只接 3V3；同时确认数据线接的是 IO42（板上已过 Q1）。

**IO0 能当普通 GPIO 用吗？** 可以，但复位时要保持高电平。本版本的 BOOT 键并不在 IO0 上。

---

```
/*---------------------------------------
- WeAct Studio Official Link
- taobao: weactstudio.taobao.com
- aliexpress: weactstudio.aliexpress.com
- github: github.com/WeActStudio
- gitee: gitee.com/WeAct-TC
- blog: www.weact-tc.cn
---------------------------------------*/
```
