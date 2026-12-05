[中文版本](./README-ZH.md)

# ESP32-S31 UART0 Test

**Board**: WeAct ESP32-S31-A core board (ESP32-S31-WROOM-3)

UART0 prints `WeAct Test` continuously; every byte received on the console cycles the WS2812 strip to another colour.

---

## 1. Wiring

| ESP32-S31 | Connect to |
|---|---|
| GPIO58 (U0TXD) | USB-TTL RXD |
| GPIO59 (U0RXD) | USB-TTL TXD |
| GND | USB-TTL GND (common ground is mandatory) |
| GPIO42 | WS2812 DIN |

UART0 on the S31 is fixed to its IOMUX pins — it **cannot** be routed elsewhere through the GPIO matrix.

---

## 2. Behaviour

- Power-up: the strip turns red (colour #1)
- Every 500 ms: one line of `WeAct Test` on the console
- On receive: the strip advances to the next colour — red → orange → yellow → green → cyan → blue → purple → red … — and the log echoes `RX(n) -> colour name | received text`
- A burst of bytes (gaps under 100 ms) counts as one frame and changes colour only once

---

## 3. Build & Flash

From the repository root:

```powershell
idf.py -C Software/02_UART_TEST build
idf.py -C Software/02_UART_TEST -p COMx flash monitor   # adjust the COM port
```

> The project ships with an `sdkconfig`, so **do not run `set-target` again** — it triggers a fullclean and rebuilds all 500+ targets. Only run `idf.py -C Software/02_UART_TEST set-target esp32s31` when switching to a new target.

The repository also ships a merged image, `uart_test_merged_20261204.bin` (bootloader + partition table + app), which can be written straight to `0x0` with Espressif's Flash Download Tool.

Serial terminal settings: **115200 / 8N1 / no flow control**. Tick "send new line", press Enter, and the strip changes colour.

---

## 4. Tunable Parameters

All at the top of `main/main.c`:

| Macro | Default | Purpose |
|---|---|---|
| `UART_BAUD_RATE` | 115200 | Baud rate |
| `UART_TX_INTERVAL_MS` | 500 | Print interval |
| `UART_RX_BURST_GAP_MS` | 100 | Gap that separates one frame from the next |
| `WS2812_LED_NUM` | 8 | LED count |
| `WS2812_BRIGHTNESS` | 20 | Brightness 0–255 |

---

## 5. Troubleshooting

- **LED lights up but the console is silent**: GPIO58 should idle at 3.3 V. Check that it goes to the adapter's RXD, not TXD.
- **Console prints fine but incoming data does not change the colour**: check that GPIO59 goes to the adapter's TXD, and that grounds are tied together.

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
