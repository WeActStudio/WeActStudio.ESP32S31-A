[中文版本](./README-ZH.md)

![WeAct ESP32-S31-A core board, 3D top view](Images/3D_ESP32S31-A_TOP_480.png)

# WeAct ESP32-S31-A Core Board (ESP32-S31-WROOM-3)

**MCU module**: Espressif ESP32-S31-WROOM-3 (dual-core 32-bit RISC-V, 320 MHz, Wi-Fi 6 + Bluetooth 5.4 + 802.15.4)

**Board revision**: V1.0 (schematic V1.0)

**Highlights**: Wi-Fi 6 / BLE / Zigbee / Thread in one module, two independent USB-C ports (USB-Serial/JTAG for one-cable flashing, USB OTG 2.0 HS), 4-bit SDIO microSD, addressable RGB LED

---

## 1. Overview

The ESP32-S31-A is a core board for Espressif's ESP32-S31 series. The module carries a dual-core 32-bit RISC-V SoC running at up to 320 MHz, with 2.4 GHz Wi-Fi 6, Bluetooth 5.4 (LE Audio and Classic BR/EDR) and IEEE 802.15.4 for Thread and Zigbee, plus a Gigabit Ethernet MAC, USB OTG 2.0 High-Speed, DVP camera and LCD interfaces.

The board breaks every functional pin of the module out on a 2.54 mm grid, and adds the peripherals you need before writing any code: two USB-C ports (one is the chip's built-in USB-Serial/JTAG, so no USB-to-UART bridge is required), a microSD socket on the dedicated SDIO pins, a WS2812 RGB LED, BOOT / RESET / KEY buttons, and a 5 V to 3.3 V 1.5 A synchronous buck converter. A single USB-C cable is enough to power, flash and debug the board; it can equally be soldered down as a minimum-system module.

Full pin definitions, power tree, electrical characteristics and mechanical dimensions are in the datasheet: **[Chinese](Doc/ESP32S31-A%20核心板数据手册.docx)** / **[English](Doc/ESP32S31-A%20Core%20Board%20Datasheet.docx)**.

---

## 2. Key Hardware Specifications

| Item       | Specification                                                                                                                |
|------------|------------------------------------------------------------------------------------------------------------------------------|
| Module     | **ESP32-S31-WROOM-3**, 22.0 × 30.0 × 3.5 mm, PCB antenna, 99 pins (incl. EPAD)                                               |
| SoC        | ESP32-S31, dual-core 32-bit RISC-V up to **320 MHz** + ULP-RISC-V coprocessor                                                |
| Memory     | 320 KB ROM, 512 KB SRAM, 32 KB LP SRAM on chip; the module adds Quad SPI flash (8/16/32 MB option) and 16 MB Octal SPI PSRAM |
| Wi-Fi      | 2.4 GHz, 1T1R, IEEE 802.11b/g/n/ax (Wi-Fi 6), 20/40 MHz, OFDMA / MU-MIMO / TWT, up to 150 Mbps                               |
| Bluetooth  | Bluetooth 5.4 (LE Audio, Mesh) and Bluetooth Classic (BR/EDR)                                                                |
| 802.15.4   | Thread 1.4, Zigbee 3.0, Matter                                                                                               |
| Power      | USB-C 5 V → Schottky OR-ing → +5 V → 1.5 A synchronous buck → 3.3 V                                                          |
| USB ports  | 2 × Type-C: **USB@FS** = USB-Serial/JTAG (flash + log, no driver work), **USB@HS** = USB OTG 2.0 High-Speed                  |
| Storage    | microSD socket TF-001B                                                                                                       |
| Buttons    | SW1 = **BOOT → IO61**, SW2 = **RESET → EN**, SW3 = **KEY → IO43** (all active low)                                           |
| LEDs       | WS2812 addressable RGB on **IO42** (via Q1 level shifter); red power LED                                                     |
| Headers    | **H1** 2×10 (IO0–IO19), **H2** 2×15 (22 GPIO + 3V3/GND/5V), **H3** 2×3 (5V/GND/EN/IO61/RX0/TX0)                              |
| Console    | UART0: TX = **GPIO58**, RX = **GPIO59** (on H3)                                                                              |
| SDIO pins  | CLK = GPIO24, CMD = GPIO25, D0–D3 = GPIO20–GPIO23, fixed IOMUX                                                               |
| Board size | ≈ 40 × 55.7 mm, 1.6 mm FR-4, 2.54 mm pitch                                                                                   |

---

## 3. Toolchain Support

- **Framework**: ESP-IDF with ESP32-S31 support; `idf.py set-target esp32s31` selects the target
- **Flashing**: use the **USB@FS** port — the chip's built-in USB Serial/JTAG enumerates as a serial port, so `idf.py -p <PORT> flash monitor` works with no buttons and no external adapter
- **Console**: UART0 on H3 at **115200-8N1**, or the same USB Serial/JTAG port
- **Manual download**: hold BOOT, tap RESET, release BOOT (needed only for a plain USB-TTL adapter on H3)
- **Arduino / other frameworks**: usable once the toolchain ships ESP32-S31 support; the board itself needs no special configuration

---

## 4. Example Projects

| Project                   | Content                                                                                                                                                                               | Peripherals           |
|---------------------------|---------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|-----------------------|
| `Software/01_WS2812_TEST` | WS2812 strip: rainbow flow by default; KEY switches to the next solid colour (red → orange → yellow → green → cyan → blue → purple) for 3 s, then flow resumes                        | RMT + IO42/IO43       |
| `Software/02_UART_TEST`   | UART0 prints `WeAct Test` every 500 ms; any received byte cycles the LED colour                                                                                                       | UART0 + WS2812        |
| `Software/03_SD_TEST`     | Full SD chain: mount FATFS, print card info, list the root directory and dump file contents, 4 MB sequential write/read with byte-for-byte verify, small-file test, throughput report | SDMMC 4-bit + FATFS   |
| `Software/04_TEST_DEMO`   | Production self-test: runs an SD card check at boot and reports on the LED strip — blue = running, **flowing rainbow = pass**, **steady red = fail**; KEY re-runs the test            | SDMMC + WS2812 + IO43 |

---

## 5. Quick Start

1. **Install** ESP-IDF with ESP32-S31 support and open an ESP-IDF terminal.
2. **Build**: `idf.py -C Software/02_UART_TEST build`. The project ships with an `sdkconfig`, so **do not run `set-target` again** — it triggers a fullclean and rebuilds every target; only use `idf.py -C Software/02_UART_TEST set-target esp32s31` when switching to a new target.
3. **Flash**: plug a USB-C cable into **USB@FS**, then `idf.py -C Software/02_UART_TEST -p COMx flash monitor`.
4. **Watch**: the LED turns red at boot, the console prints `WeAct Test` twice a second, and typing anything in the monitor changes the LED colour.

> Use **USB@FS** for the first bring-up. USB@HS only enumerates once firmware with USB OTG support is running.

---

## 6. Feature Highlights

- **One cable, no adapter**: the USB-Serial/JTAG port handles power, flashing and logs — no CH340/CP210x needed
- **Two independent USB-C ports**: USB@HS is a real USB 2.0 High-Speed OTG port, useful for mass-storage, HID or camera-class experiments
- **Multiprotocol radio**: Wi-Fi 6, BLE 5.4 and 802.15.4 can run concurrently, which makes the board a natural Thread/Zigbee border router or Matter bridge
- **4-bit SDIO storage**: the TF socket uses the module's dedicated SDIO pins (not SPI)
- **Full pin fan-out**: 44 GPIO reachable — 42 on headers, IO60 on test point T1, IO61 on H3
- **Power flexibility**: powered from either USB-C port, from 5 V on the headers, or directly from a regulated 3.3 V rail

---

## 7. Repository Contents

| Path              | Content                                                                                                                                          |
|-------------------|--------------------------------------------------------------------------------------------------------------------------------------------------|
| `Doc/`            | [Chinese datasheet](Doc/ESP32S31-A%20核心板数据手册.docx), [English datasheet](Doc/ESP32S31-A%20Core%20Board%20Datasheet.docx), HTML sources     |
| `Doc/Datasheets/` | Espressif official documents: ESP32-S31 datasheet, TRM, hardware design guidelines, WROOM-3 module datasheet, errata (English editions in `en/`) |
| `Hardware/`       | [Schematic SCH_ESP32S31-A.pdf](Hardware/SCH_ESP32S31-A.pdf) (V1.0)                                                                               |
| `Software/`       | 4 ESP-IDF projects: `01_WS2812_TEST`, `02_UART_TEST`, `03_SD_TEST`, `04_TEST_DEMO`, each with its own README and a merged factory image          |
| `Images/`         | [3D render](Images/3D_ESP32S31-A_TOP.png)                                                                                                        |

---

## 8. Hardware & Design Notes

- **BOOT pin**: the download button pulls **IO61** low. IO0 is on H1-4 and is *not* the boot button, although its strapping level still matters at reset.
- **Never back-feed 3V3**: the 3V3 pins of H2 are the output of the on-board buck converter. Remove all 5 V sources before injecting 3.3 V there.
- **5 V pins are bidirectional**: H2-27/29 and H3-1 sit behind D1/D2, so they can source the board *or* be fed externally without pushing current back into the USB ports.
- **WS2812 needs 5 V**: the LED stays dark when the board is powered from 3V3 only. IO42 still toggles, but into an unpowered load.
- **No card detect**: the socket's SW pin is grounded, so firmware cannot see insertion — poll the card or mount on demand.
- **Sink only**: both Type-C ports have 5.1 K CC pull-downs; the board can be powered by a PD charger but cannot supply 5 V to a peripheral.
- **Antenna keep-out**: keep copper, batteries and metal away from the module antenna, including the part overhanging the PCB edge.

---

## 9. FAQ

**`idf.py flash` cannot connect?** Make sure the cable is in **USB@FS**, not USB@HS, and that the port is not a charge-only cable. USB@FS is the chip's own USB Serial/JTAG, so no driver is required on Windows 10/11.

**Port disappears after reset?** Some USB hubs drop the USB Serial/JTAG device during reset. Connect the board directly to the PC or use a powered hub.

**SD card fails to mount?** Check that the card is FAT32/exFAT, that all six SDIO lines are on GPIO20–25, and that the bus width matches the wiring (`SD_BUS_WIDTH` = 1 for a 3-wire hookup). Long jumper wires need external 10 K pull-ups.

**Garbled serial output?** UART0 runs at **115200-8N1**; verify TX/RX are crossed (adapter TX → H3-5/RX0) and that grounds are common.

**LED strip does nothing?** The WS2812 is on +5 V — power the board from USB, not from the 3V3 pins. Also confirm the strip data line is IO42 (through Q1 on the board).

**Can I use IO0 as a normal GPIO?** Yes, but keep it high at reset. It is not the boot button on this revision.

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
