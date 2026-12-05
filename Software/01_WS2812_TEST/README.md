[中文版本](./README-ZH.md)

# S31 WS2812 Colour Cycling on Key Press (Red, Orange, Yellow, Green, Cyan, Blue, Purple)

**Board**: WeAct ESP32-S31-A core board (ESP32-S31-WROOM-3)

A WS2812 strip demo for the ESP32-S31: the strip runs a rainbow by default, and each key press switches it to the next solid colour for 3 seconds, after which the rainbow resumes automatically.

---

## 1. Wiring

| Signal     | ESP32-S31    | Notes                                                                                        |
| ---------- | ------------ | -------------------------------------------------------------------------------------------- |
| WS2812 DIN | **GPIO42**   | Data input — connect to the strip's DIN, not DOUT                                            |
| Button     | **GPIO43**   | Internal pull-up, other leg to GND, active low                                               |
| WS2812 VCC | 5 V or 3.3 V | Per the LED datasheet; use a separate 5 V supply for long strips                             |
| Ground     | GND          | The external supply must share ground with the ESP32, otherwise the data stream is corrupted |

---

## 2. Build & Flash

From the repository root:

```powershell
idf.py -C Software/01_WS2812_TEST build
idf.py -C Software/01_WS2812_TEST -p COMx flash monitor   # adjust the COM port
```

> The project ships with an `sdkconfig`, so **do not run `set-target` again** — it triggers a fullclean and rebuilds all 500+ targets. Only run `idf.py -C Software/01_WS2812_TEST set-target esp32s31` when switching to a new target.

The repository also ships a merged image, `ws2812_test_merged_20261204.bin` (bootloader + partition table + app), which can be written straight to `0x0` with Espressif's Flash Download Tool if you would rather skip the toolchain setup.

---

## 3. Behaviour

| State               | What you see                                                                                                    |
| ------------------- | --------------------------------------------------------------------------------------------------------------- |
| Power-up            | A rainbow flows along the strip (8 LEDs, 45° apart)                                                             |
| One key press       | The whole strip switches to the next solid colour: red → orange → yellow → green → cyan → blue → purple → red … |
| After switching     | That colour is held for **3 s** and not refreshed                                                               |
| After 3 s           | The rainbow resumes from that colour's hue — no visible jump                                                    |
| Press while holding | Immediately advances to the next colour and restarts the 3 s timer                                              |

Two details worth knowing:

- The colour index persists across the timeout, so a 3 s expiry does not reset it to red. Eight presses complete exactly one cycle.
- The button is **falling-edge triggered** (one step per press), so holding it does not race through colours; 20 ms of debounce keeps contact bounce out.

---

## 4. Tunable Parameters

All at the top of `main/main.c`:

| Macro               | Default | Purpose                                                                                 |
| ------------------- | ------- | --------------------------------------------------------------------------------------- |
| `WS2812_GPIO`       | 42      | Data pin                                                                                |
| `WS2812_LED_NUM`    | 8       | LED count — **set this to the number you actually have**                                |
| `WS2812_BRIGHTNESS` | 10      | Brightness 0–255; 10 is already very dim (night/desk use), 40–80 is comfortable indoors |
| `BTN_GPIO`          | 43      | Button pin                                                                              |
| `BTN_DEBOUNCE_MS`   | 20      | Debounce time                                                                           |
| `HOLD_DURATION_MS`  | 3000    | How long a solid colour is held                                                         |
| `FRAME_INTERVAL_MS` | 10      | Rainbow refresh interval; 10 ms ≈ 100 fps                                               |
| `HUE_STEP`          | 2       | Hue step per frame — larger flows faster (10 ms × 2° ≈ one revolution per 1.8 s)        |

The colours themselves live in `kSolidHues[]` as hues (0 red, 30 orange, 55 yellow, 120 green, 180 cyan, 240 blue, 285 purple). Edit that array to retune or add/remove colours, and update `kSolidNames[]` in step so the log still prints the right names.

---

## 5. Implementation Notes

1. **New RMT API** (`driver/rmt_tx.h` + `rmt_new_bytes_encoder`). ESP-IDF 6.x removed the legacy `driver/rmt.h` entirely, so the `rmt_config()` / `rmt_write_items()` calls found in most v4/v5 tutorials will not compile here.
2. **Component dependencies must be explicit**: the v6 umbrella `driver` component no longer pulls in the GPIO/RMT headers, so `main/CMakeLists.txt` needs `PRIV_REQUIRES esp_driver_gpio esp_driver_rmt esp_timer`.
3. **10 MHz resolution** (1 tick = 0.1 µs) with T0H/T1H = 0.3/0.9 µs — the same timings as Espressif's `led_strip` component, compatible with WS2812 / WS2812B / SK6812.
4. **The byte order is GRB**, not RGB. Sending RGB swaps red and green.
5. **Hold the line low for > 50 µs after sending** to latch the data, otherwise the last LED flickers or shows the wrong colour. The code uses `esp_rom_delay_us(80)`.
6. Call `rmt_tx_wait_all_done` after each frame before starting the next one, so a frame is never overwritten mid-transmission.

---

## 6. If the Build Hangs

On Windows the parallel build occasionally stalls near the end (`build\.ninja_lock` left behind, process CPU at zero). To recover:

```powershell
# clean up after interrupting
Remove-Item build\.ninja_lock -Force
cd build
ninja -j1
```

Finishing single-threaded usually takes under a minute.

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
