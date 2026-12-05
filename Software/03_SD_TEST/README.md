[中文版本](./README-ZH.md)

# S31 SD Card Test (4-bit SDMMC + FATFS)

**Board**: WeAct ESP32-S31-A core board (ESP32-S31-WROOM-3)

A full-chain SD card self-test for the ESP32-S31: mount FATFS → print card info → list the root directory and **dump file contents** → write/read 4 MB sequentially with byte-for-byte verification → small-file write test → report capacity and throughput.

---

## 1. Wiring

SDMMC on the S31 is **fixed to its IOMUX pins** — there is no GPIO matrix, so the pins cannot be reassigned the way SPI pins can.

| Signal | ESP32-S31 | Notes |
|---|---|---|
| CLK | **GPIO24** | Clock |
| CMD | **GPIO25** | Command, needs a 10 k pull-up to 3.3 V |
| D0 | **GPIO20** | Data, needs a 10 k pull-up |
| D1 | **GPIO21** | Data, needs a 10 k pull-up |
| D2 | **GPIO22** | Data, needs a 10 k pull-up |
| D3 | **GPIO23** | Data, needs a 10 k pull-up |
| VDD | 3.3 V | Socket supply (3.3 V cards; a 5 V socket needs level shifting) |
| GND | GND | Common ground is mandatory |

> If only CLK/CMD/D0 are wired, set `SD_BUS_WIDTH` to `1`, otherwise initialisation fails.
> The on-board TF socket normally carries its own 10 k pull-ups. When wiring an external socket with jumper wires you **must add your own** — the internal pull-ups are only good enough for short traces.

---

## 2. Behaviour

The test runs once at power-up and prints at 115200:

```
I (430) sd_test: ===== ESP32-S31 SD 卡测试开始 =====
I (450) sd_test: 尝试挂载: 40 MHz, 4 位总线
I (500) sd_test: 挂载成功，挂载点 /sdcard
Name: SD32G  Type: SDHC  Speed: 38.46 MHz (limit: 40.00 MHz)  Size: 31984MB
SSR: bus_width=4
I (510) sd_test: 分区容量: 总 31984 MB, 可用 31983 MB, 已用 0 MB
I (510) sd_test: 根目录内容:
I (510) sd_test:   notes.txt                        62 字节
I (520) sd_test:   logo.bmp                       1024 字节
I (520) sd_test: ----- SD 卡文件内容 -----
I (530) sd_test: [notes.txt] 62 字节
I (530) sd_test:   | ESP32-S31 SD card test
I (530) sd_test:   | hello from FATFS
I (540) sd_test: [logo.bmp] 1024 字节
I (540) sd_test:   (二进制文件，按十六进制显示)
I (540) sd_test:   0000: 42 4D 00 04 00 00 00 00 00 00 36 00 00 00 28 00 |BM........6...(.|
I (550) sd_test:   0010: 00 00 20 00 00 00 20 00 00 00 01 00 18 00 00 00 |.. ... .........|
I (560) sd_test:   ... (文件共 1024 字节，只显示前 512 字节)
I (1460) sd_test: 顺序写 4096 KB 用时 597 ms -> 6860 KB/s
I (1940) sd_test: 顺序读 4096 KB 用时 481 ms -> 8515 KB/s，数据校验通过
I (2160) sd_test: 小文件写 20 个 × 16 KB 用时 218 ms -> 1467 KB/s
I (2170) sd_test: 总线     : 4 位 @ 38461 kHz
```

> The sample above is verbatim — the firmware logs in Chinese.

When it finishes it **deletes the files and directories it created**, so nothing is left behind on your card. Press RST to run it again.

---

## 3. Measured Throughput

Rough figures with a 4-bit bus and a healthy card:

| Clock | Sequential write | Sequential read |
|---|---|---|
| 20 MHz | 1–2 MB/s | 2–3 MB/s |
| 40 MHz HS | 6–8.5 MB/s | 8–10 MB/s |

On a genuine 32 GB card (4-bit, 38.46 MHz): write **6860 KB/s** (6.7 MB/s), read **8515 KB/s** (8.3 MB/s), small-file write 1467 KB/s. The theoretical ceiling for 4-bit SD at 40 MHz is about 20 MB/s; 8 MB/s in practice is the normal cost of protocol overhead plus the FAT layer.

**If throughput is 5–10× worse** (say 600 KB/s write, 3.5 MB/s read), the code is not at fault — the card's write performance is. Reads stream data out, while writes go through erase block → program page → FAT update; cheap high-capacity cards have no SLC cache, so write amplification is severe. Swap in a genuine Class10 / U1 card and writes usually jump past 5 MB/s immediately.

Numbers well below the table above are also rarely a code problem. Check instead for: missing or oversized pull-ups, overly long jumper wires, a poor socket contact, or a genuinely slow card (Class 4).

---

## 4. Two Log Lines That Mislead

| Log | Meaning | Action |
|---|---|---|
| `spi_flash: Detected size(16384k) larger than the size in the binary image header(2048k)` | The chip has 16 MB, but the build was configured for 2 MB, so the image header says 2 MB | `sdkconfig.defaults` already sets `CONFIG_ESPTOOLPY_FLASHSIZE_16MB=y`; rebuild and it disappears |
| `statvfs 失败: errno=88` | 88 = ENOSYS — the FATFS VFS layer **does not implement statvfs** | The code uses `esp_vfs_fat_info()` instead; the card is fine |

---

## 5. Diagnosing a Failed Mount

The code tries 40 MHz first, falls back to 20 MHz, and only reports an error when both attempts fail. The log separates two classes of cause:

1. **`ESP_FAIL` (filesystem layer)** — the card talks, but the FAT cannot be parsed. Most often the card is **exFAT** (the factory default on cards above 64 GB). FATFS does not support exFAT, so the card must be formatted as **FAT32** first.
   - Windows offers no FAT32 option for cards above 32 GB; use `DiskGenius` or the `fat32format` utility.
2. **Any other error code (hardware layer)** — `ESP_ERR_TIMEOUT`, `ESP_ERR_INVALID_RESPONSE` and friends. Check in this order: is the supply 3.3 V with enough current (a write burst can draw 100 mA+), do CMD and D0–D3 all have 10 k pull-ups, are the pins actually the right ones, is the socket properly soldered.

**Auto-format**: set `SD_FORMAT_IF_MOUNT_FAILED` to `1` in `main.c` and a failed mount formats the card as FAT32. **This wipes the whole card** — only use it on a known-empty test card.

---

## 6. Dumping SD Card Contents

After a successful mount, plain files in the **root directory** are read out and printed (after the directory listing, before the read/write test):

| File type | How it is shown |
|---|---|
| Text (no NUL, no control characters) | Printed line by line with a `\| ` prefix; lines longer than 96 characters wrap |
| Binary | 16 bytes per line: offset + hex + `\|ASCII\|` |

Limits and rules:

- Each file is read up to `SD_DUMP_MAX_BYTES` (512 bytes); beyond that the log says "file is N bytes, showing the first N bytes"
- At most `SD_DUMP_MAX_FILES` (6) files are dumped; the rest are only counted and reported
- Empty files print "empty file, skipped"; subdirectories are not expanded (they only appear by name in the listing)
- `sdtest.*` and `small` are this project's own test artefacts and are skipped on purpose, so your test data is never mistaken for user files
- Set `SD_DUMP_FILE_CONTENT` to `0` to drop this section entirely and keep only the directory listing

Only the root directory is read. To dump a subdirectory, change `MOUNT_POINT` inside `show_root_file_contents()` to a concrete path (for example `MOUNT_POINT "/photos"`).

---

## 7. Tunable Parameters

All at the top of `main/main.c`:

| Macro | Default | Purpose |
|---|---|---|
| `SD_BUS_WIDTH` | 4 | Bus width; set to 1 when only three data lines are wired |
| `SD_FREQ_HS_KHZ` | 40000 | High-speed clock; falls back to 20 MHz on failure |
| `SD_FORMAT_IF_MOUNT_FAILED` | 0 | 1 = format on a failed mount (wipes the card) |
| `TEST_FILE_SIZE` | 4 MB | Payload size for the sequential test |
| `TEST_CHUNK_SIZE` | 32 KB | Block size per fwrite/fread |
| `SMALL_FILE_COUNT` / `SMALL_FILE_SIZE` | 20 / 16 KB | Small-file test scale |
| `SD_DUMP_FILE_CONTENT` | 1 | 1 = dump root files after mounting, 0 = names only |
| `SD_DUMP_MAX_FILES` | 6 | How many files to dump |
| `SD_DUMP_MAX_BYTES` | 512 | How many bytes to read per file |

---

## 8. Build & Flash

From the repository root:

```powershell
idf.py -C Software/03_SD_TEST build
idf.py -C Software/03_SD_TEST -p COMx flash monitor   # adjust the COM port
```

> The project ships with an `sdkconfig`, so **do not run `set-target` again** — it triggers a fullclean and rebuilds every target. Only run `idf.py -C Software/03_SD_TEST set-target esp32s31` when switching to a new target.

The repository also ships a merged image, `sd_test_merged_20261204.bin` (bootloader + partition table + app), which can be written straight to `0x0` with Espressif's Flash Download Tool.

---

## 9. If the Build Hangs

On Windows the parallel build occasionally stalls near the end (`build\.ninja_lock` left behind, process CPU at zero). To recover:

```powershell
Remove-Item build\.ninja_lock -Force
cd build
ninja -j1
```

A first full build of this project takes about 8 minutes single-threaded.

---

## 10. Implementation Notes

1. **SDMMC through the legacy host API**: `SDMMC_HOST_DEFAULT()` + `SDMMC_SLOT_CONFIG_DEFAULT()` + `esp_vfs_fat_sdmmc_mount()`. The S31 defaults already set `slot` to `SDMMC_HOST_SLOT_0` and map the six pins listed above, so nothing has to be filled in by hand.
2. **DDR mode**: the S31 host enables `SDMMC_HOST_FLAG_DDR` by default, but it degrades automatically when only three data lines are wired or the card does not support it — no action needed.
3. **`fsync()` is not optional**: with `fclose()` alone the data is still sitting in the FAT cache, which inflates the measured write speed several-fold.
4. **Component dependencies**: `main/CMakeLists.txt` must list `PRIV_REQUIRES esp_driver_sdmmc sdmmc fatfs vfs esp_timer`, because `MINIMAL_BUILD ON` is enabled.
5. **No `%f` needed**: IDF's default nano printf has no floating point, so every speed is printed as an integer in KB/s.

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
