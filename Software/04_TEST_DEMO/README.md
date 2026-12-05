[中文版本](./README-ZH.md)

# TEST_DEMO: SD Card Self-Test with WS2812 Result Indicator

**Board**: WeAct ESP32-S31-A core board (ESP32-S31-WROOM-3)

Runs an SD card self-test at every power-up and **reports the result through the LED strip colour**:

| LED strip           | Meaning                 |
| ------------------- | ----------------------- |
| Steady blue         | Test in progress        |
| **Flowing rainbow** | SD self-test **passed** |
| **Steady red**      | SD self-test **failed** |

You can tell whether the board and card are healthy without a serial console — handy for production or post-assembly checks. Once it passes, the strip keeps running the rainbow, so it doubles as a "board is alive" power indicator.

---

## 1. Wiring

### WS2812 (indicator)

| Signal | ESP32-S31                    |
| ------ | ---------------------------- |
| DIN    | **GPIO42**                   |
| VCC    | 5 V  (per the LED datasheet) |
| GND    | GND                          |

### Button (optional — re-run the test)

| Signal    | ESP32-S31                     |
| --------- | ----------------------------- |
| One leg   | **GPIO43** (internal pull-up) |
| Other leg | GND                           |

The board works without the button; you just cannot re-run the test on the spot.

### SD card

SDMMC on the S31 is **fixed to its IOMUX pins** — there is no GPIO matrix, so the pins cannot be reassigned the way SPI pins can:

| Signal | Pin    | Notes                                  |
| ------ | ------ | -------------------------------------- |
| CLK    | GPIO24 | Clock                                  |
| CMD    | GPIO25 | Command, needs a 10 k pull-up to 3.3 V |
| D0     | GPIO20 | Data, needs a 10 k pull-up             |
| D1     | GPIO21 | Data, needs a 10 k pull-up             |
| D2     | GPIO22 | Data, needs a 10 k pull-up             |
| D3     | GPIO23 | Data, needs a 10 k pull-up             |
| VDD    | 3.3 V  | Socket supply                          |
| GND    | GND    | Common ground                          |

> If only CLK/CMD/D0 are wired, set `SD_BUS_WIDTH` to `1`, otherwise 4-bit initialisation fails.

---

## 2. Pass Criteria

**All** of the following must succeed; any failure turns the strip red immediately:

1. FATFS mounts (40 MHz HS first, automatically retried at 20 MHz)
2. A 64 KB test file can be created and written (including `fsync`, so the data really reaches the card)
3. Reading it back and comparing **byte by byte** matches completely
4. Unmounting succeeds

The test file is deleted afterwards (`/sdcard/selftest.bin`), so nothing is left on the card. The card is **never formatted** — `format_if_mount_failed` is hard-wired to `false`.

---

## 3. Sample Serial Output

A passing run:

```
I (300) test_demo: 初始化 WS2812: GPIO42, 8 颗灯珠
I (310) test_demo: ===== 开始自检 =====
I (320) test_demo: 挂载 SD: 40 MHz, 4 位总线
I (380) test_demo: 挂载成功
Name: SD32G  Type: SDHC  Speed: 38.46 MHz (limit: 40.00 MHz)  Size: 31984MB
I (390) test_demo: 写入 64 KB 完成，开始读回校验
I (450) test_demo: 读写校验通过
I (470) test_demo: >>> 自检通过, 灯带彩色流动
I (470) test_demo: ===== 自检结束, 按 IO43 可重测 =====
```

> The sample is verbatim — the firmware logs in Chinese.

A failing run names the step that failed:

```
E (380) test_demo: SD 挂载失败: ESP_FAIL
E (380) test_demo: 文件系统无法识别: 卡可能不是 FAT32 (FATFS 不支持 exFAT)
E (390) test_demo: >>> 自检失败, 灯带红色
```

---

## 4. Why It Turns Red

Common causes, most likely first:

1. **The card is not FAT32** — FATFS does not support exFAT, which is the factory default above 64 GB. Convert it with DiskGenius or fat32format.
2. **Missing pull-ups** — CMD / D0–D3 without 10 k to 3.3 V. The on-board TF socket normally has them; an external socket on jumper wires needs its own.
3. **Insufficient supply** — a write burst can draw 100 mA+, and an unstable 3.3 V rail drops the card. Prefer a short, thick USB cable.
4. **Wrong pins or a cold joint** — recheck the six lines in the table above.
5. **Card not seated, or simply dead** — try another card.

In the log, `ESP_FAIL` is a filesystem-layer error (the card talks but the FAT cannot be parsed); any other code points at the hardware layer (timing, power, wiring).

---

## 5. Tunable Parameters

All at the top of `main/main.c`:

| Macro               | Default | Purpose                                                                 |
| ------------------- | ------- | ----------------------------------------------------------------------- |
| `WS2812_GPIO`       | 42      | Strip data pin                                                          |
| `WS2812_LED_NUM`    | 8       | LED count — set to what you actually have                               |
| `WS2812_BRIGHTNESS` | 40      | Brightness 0–255; 10 is dim, 40 is clear indoors                        |
| `BTN_GPIO`          | 43      | Re-test button                                                          |
| `BTN_RETEST_ENABLE` | 1       | 0 = test once at power-up, button ignored                               |
| `SD_BUS_WIDTH`      | 4       | Set to 1 when only three data lines are wired                           |
| `SD_FREQ_HS_KHZ`    | 40000   | High-speed clock; falls back to 20 MHz on failure                       |
| `SD_TEST_SIZE`      | 64 KB   | Payload size for the self-test                                          |
| `RAINBOW_FRAME_MS`  | 10      | Rainbow frame interval after a pass; 10 ms ≈ 100 fps                    |
| `RAINBOW_HUE_STEP`  | 2       | Hue step per frame — larger flows faster (2 ≈ one revolution per 1.8 s) |

Changing the colours: the failure colour is `strip_show_rgb(255, 0, 0)` inside `run_selftest()`, and its arguments are **RGB** (the function converts to the GRB order WS2812 needs and applies the brightness scale). The pass effect is `strip_show_rainbow()` + `hsv2rgb()`; edit there for a one-way sweep, breathing effect, and so on.

---

## 6. Build & Flash

From the repository root:

```powershell
idf.py -C Software/04_TEST_DEMO build
idf.py -C Software/04_TEST_DEMO -p COMx flash monitor   # adjust the COM port
```

> The project ships with an `sdkconfig`, so **do not run `set-target` again** — it triggers a fullclean and rebuilds every target. Only run `idf.py -C Software/04_TEST_DEMO set-target esp32s31` when switching to a new target.

The repository also ships a merged image, `test_demo_merged_20261204.bin` (bootloader + partition table + app), which production can write straight to `0x0` with Espressif's Flash Download Tool.

---

## 7. Implementation Notes

1. **WS2812 through the new RMT API**: `rmt_new_tx_channel` + `rmt_new_bytes_encoder`, 10 MHz resolution, T0H/T1H = 0.3/0.9 µs, compatible with WS2812/B/SK6812. IDF 6.x removed the legacy RMT driver.
2. **Colour scaling**: `strip_show_rgb()` scales by `WS2812_BRIGHTNESS` internally, so passing 255 still respects the configured brightness.
3. **Blue first, then rainbow or red**: the strip is blue during the test so nobody mistakes the power-up flash for "already passed".
4. **Non-blocking main loop**: the button uses a sample + debounce + falling-edge state machine with no `while` wait for release, so the rainbow keeps flowing while the button is held (an earlier blocking version froze the animation).
5. **The self-test never formats**: `format_if_mount_failed = false` — better a red light than wiping your card.
6. **`fsync()` is not optional**: with `fclose()` alone the data is still in the FAT cache, and a "successful" write does not mean it reached the card.
7. **Component dependencies**: `main/CMakeLists.txt` must list `PRIV_REQUIRES esp_driver_gpio esp_driver_rmt esp_timer esp_driver_sdmmc sdmmc fatfs vfs`, because `MINIMAL_BUILD ON` is enabled.
8. **`sdmmc_host_deinit()` takes no arguments on the S31**; call it before retrying at another clock, otherwise you get `INVALID_STATE`.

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
