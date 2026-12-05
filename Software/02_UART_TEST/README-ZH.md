[English Version](./README.md)

# ESP32-S31 UART0 测试

**适用板卡**：WeAct ESP32-S31-A 核心板（ESP32-S31-WROOM-3）

串口 0 持续输出 `WeAct Test`；串口收到任何数据，WS2812 就换一种颜色。

---

## 1. 接线

| ESP32-S31 | 接到 |
|---|---|
| GPIO58 (U0TXD) | USB-TTL 的 RXD |
| GPIO59 (U0RXD) | USB-TTL 的 TXD |
| GND | USB-TTL 的 GND（必须共地） |
| GPIO42 | WS2812 的 DIN |

S31 的 UART0 走固定 IOMUX，**不能**用 GPIO Matrix 改到别的脚。

---

## 2. 行为

- 上电：灯带亮红色（第 1 种颜色）
- 每 500 ms：串口输出一行 `WeAct Test`
- 串口收到数据：灯带切到下一种颜色，顺序为红 → 橙 → 黄 → 绿 → 青 → 蓝 → 紫 → 红 …，同时回显 `RX(n) -> 颜色名 | 收到的内容`
- 同一帧数据（停顿小于 100 ms）只算一次，只换一次颜色

---

## 3. 编译烧录

在仓库根目录执行：

```powershell
idf.py -C Software/02_UART_TEST build
idf.py -C Software/02_UART_TEST -p COMx flash monitor   # COM 口按实际改
```

> 工程内已带 `sdkconfig`，**不要再 `set-target`**，否则会 fullclean 重编全部 500+ 目标。只有换新目标时才需要 `idf.py -C Software/02_UART_TEST set-target esp32s31`。

仓库内另附合并固件 `uart_test_merged_20261204.bin`（含 bootloader、分区表与 app），可用乐鑫 Flash Download Tool 直接烧到 `0x0`。

串口工具参数：**115200 / 8N1 / 无流控**，勾选「发送新行」后敲回车即可看到换色。

---

## 4. 可调参数

均在 `main/main.c` 顶部：

| 宏 | 默认 | 说明 |
|---|---|---|
| `UART_BAUD_RATE` | 115200 | 波特率 |
| `UART_TX_INTERVAL_MS` | 500 | 输出间隔 |
| `UART_RX_BURST_GAP_MS` | 100 | 判定为「新的一帧」的间隔 |
| `WS2812_LED_NUM` | 8 | 灯珠数量 |
| `WS2812_BRIGHTNESS` | 20 | 亮度 0–255 |

---

## 5. 排查

- **只看到灯亮、串口没输出**：量 GPIO58 空闲应为 3.3 V，检查是否接到工具的 RXD 而不是 TXD。
- **串口有输出但发数据不换色**：检查 GPIO59 是否接到工具的 TXD，以及是否共地。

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
