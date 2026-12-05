[English Version](./README.md)

# S31 SD 卡测试（SDMMC 4 位 + FATFS）

**适用板卡**：WeAct ESP32-S31-A 核心板（ESP32-S31-WROOM-3）

ESP32-S31 的 SD 卡全链路自检：挂载 FATFS → 打印卡信息 → 列出根目录并**显示文件内容** → 顺序读写 4 MB 并逐字节校验 → 小文件写测试 → 打印容量与吞吐。

---

## 1. 接线

S31 的 SDMMC **只能走固定 IOMUX 引脚**（没有 GPIO Matrix，不能像 SPI 那样随便改脚）。

| 信号 | ESP32-S31 | 说明 |
|---|---|---|
| CLK | **GPIO24** | 时钟 |
| CMD | **GPIO25** | 命令，需 10 k 上拉到 3.3 V |
| D0 | **GPIO20** | 数据，需 10 k 上拉 |
| D1 | **GPIO21** | 数据，需 10 k 上拉 |
| D2 | **GPIO22** | 数据，需 10 k 上拉 |
| D3 | **GPIO23** | 数据，需 10 k 上拉 |
| VDD | 3.3 V | 卡座供电（3.3 V 卡；5 V 卡座要加电平转换） |
| GND | GND | 必须共地 |

> 只接了 CLK/CMD/D0 三根数据线时，把 `SD_BUS_WIDTH` 改成 `1`，否则初始化会失败。
> 板载 TF 座一般自带 10 k 上拉；用排线外接卡座时**必须自己加上拉**，内部上拉只够调试、长线必挂。

---

## 2. 运行行为

上电即跑一次，串口打印（115200）：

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

跑完会**删掉自己建的测试文件和目录**，不在你卡上留垃圾。想反复测就按 RST 复位。

---

## 3. 实测速度参考

4 位总线、卡没问题的情况下大致水平：

| 频率 | 顺序写 | 顺序读 |
|---|---|---|
| 20 MHz | 1–2 MB/s | 2–3 MB/s |
| 40 MHz HS | 6–8.5 MB/s | 8–10 MB/s |

实测 32 GB 正牌卡（4 位、38.46 MHz）：写 **6860 KB/s**（6.7 MB/s）、读 **8515 KB/s**（8.3 MB/s）、小文件写 1467 KB/s。4 位 SD 在 40 MHz 下的理论上限约 20 MB/s，实测到 8 MB/s 属于协议开销 + FAT 层的正常水平。

**如果读写差到 5–10 倍**（例如写 600 KB/s、读 3.5 MB/s），那不是代码问题，是卡的写性能差：读是顺序吐数据，写要走「擦除块 → 改页 → 更新 FAT」，廉价扩容卡没有 SLC 缓存，写放大很严重。换一张正规 Class10 / U1 卡，写速度通常会直接跳到 5 MB/s 以上。

明显低于上表区间通常不是代码问题，而是：上拉缺失/阻值太大、排线太长、卡座接触不良、卡本身是低速卡（Class 4）。

---

## 4. 两个容易误判的日志

| 日志 | 含义 | 处理 |
|---|---|---|
| `spi_flash: Detected size(16384k) larger than the size in the binary image header(2048k)` | 芯片 16 MB，但编译时按 2 MB 配置，镜像头写的是 2 MB | `sdkconfig.defaults` 里已设 `CONFIG_ESPTOOLPY_FLASHSIZE_16MB=y`，重新 build 即消失 |
| `statvfs 失败: errno=88` | 88 = ENOSYS。FATFS 的 VFS 层**不实现 statvfs** | 已改用 `esp_vfs_fat_info()`，这不是卡的问题 |

---

## 5. 挂载失败怎么查

程序先按 40 MHz 试，失败自动退到 20 MHz，两次都失败才会报错退出。日志会区分两类原因：

1. **`ESP_FAIL`（文件系统层）** —— 卡能通信但 FAT 表读不懂。最常见是卡是 **exFAT**（64 GB 以上出厂默认）。FATFS 不支持 exFAT，必须先格式化成 **FAT32**。
   - Windows 对 32 GB 以上的卡不提供 FAT32 格式化选项，用 `DiskGenius` 或 `fat32format` 工具。
2. **其他错误码（硬件层）** —— `ESP_ERR_TIMEOUT` / `ESP_ERR_INVALID_RESPONSE` 之类。按顺序查：供电是否 3.3 V 且电流够（写卡瞬间可到 100 mA+）、CMD/D0–D3 是否都有 10 k 上拉、引脚是否真的对上、卡座是否虚焊。

**自动格式化**：把 `main.c` 里 `SD_FORMAT_IF_MOUNT_FAILED` 改成 `1`，挂载失败时会直接把卡格式化成 FAT32。**会清空整张卡**，只在确认是无数据的测试卡时用。

---

## 6. 显示 SD 卡内容

挂载成功后会把**根目录**里的普通文件逐个读出来打印（在目录列表之后，测试读写之前）：

| 文件类型 | 显示方式 |
|---|---|
| 文本（无 NUL、无控制字符） | 按行打印，每行前缀 `\| `，超过 96 字符自动折行 |
| 二进制 | 16 字节一行：偏移 + 十六进制 + `\|ASCII\|` |

限制与规则：

- 每个文件最多读 `SD_DUMP_MAX_BYTES`（512 字节），超出会打印「文件共 N 字节，只显示前 N 字节」
- 最多显示 `SD_DUMP_MAX_FILES`（6）个文件，剩下的只统计数量并提示
- 空文件显示「空文件，跳过」；子目录不展开（只列名字在目录列表里）
- `sdtest.*` 与 `small` 是本工程自己生成的测试产物，主动跳过，避免把自己的测试数据当用户文件打印
- 不想要这一段就把 `SD_DUMP_FILE_CONTENT` 改成 `0`，编译后只剩目录列表

只读根目录。要看子目录里的文件，把 `show_root_file_contents()` 里的 `MOUNT_POINT` 换成具体路径（例如 `MOUNT_POINT "/photos"`）即可。

---

## 7. 可调参数

均在 `main/main.c` 顶部：

| 宏 | 默认 | 作用 |
|---|---|---|
| `SD_BUS_WIDTH` | 4 | 总线位宽，只接 3 根数据线时改 1 |
| `SD_FREQ_HS_KHZ` | 40000 | 高速档频率，失败自动退 20 MHz |
| `SD_FORMAT_IF_MOUNT_FAILED` | 0 | 1 = 挂载失败自动格式化（清空卡） |
| `TEST_FILE_SIZE` | 4 MB | 顺序读写测试的数据量 |
| `TEST_CHUNK_SIZE` | 32 KB | 单次 fwrite/fread 块大小 |
| `SMALL_FILE_COUNT` / `SMALL_FILE_SIZE` | 20 / 16 KB | 小文件测试规模 |
| `SD_DUMP_FILE_CONTENT` | 1 | 1 = 挂载后打印根目录文件内容，0 = 只列文件名 |
| `SD_DUMP_MAX_FILES` | 6 | 最多显示几个文件的内容 |
| `SD_DUMP_MAX_BYTES` | 512 | 每个文件最多读多少字节 |

---

## 8. 编译烧录

在仓库根目录执行：

```powershell
idf.py -C Software/03_SD_TEST build
idf.py -C Software/03_SD_TEST -p COMx flash monitor   # COM 口按实际改
```

> 工程内已带 `sdkconfig`，**不要再 `set-target`**，否则会 fullclean 重编全部目标。只有换新目标时才需要 `idf.py -C Software/03_SD_TEST set-target esp32s31`。

仓库内另附合并固件 `sd_test_merged_20261204.bin`（含 bootloader、分区表与 app），可用乐鑫 Flash Download Tool 直接烧到 `0x0`。

---

## 9. 编译卡住

Windows 上并行编译到尾声偶发挂起（`build\.ninja_lock` 残留、进程 CPU 归零）。遇到时：

```powershell
Remove-Item build\.ninja_lock -Force
cd build
ninja -j1
```

本工程首次全量构建用单线程约 8 分钟。

---

## 10. 实现要点

1. **SDMMC 走 legacy host API**：`SDMMC_HOST_DEFAULT()` + `SDMMC_SLOT_CONFIG_DEFAULT()` + `esp_vfs_fat_sdmmc_mount()`。S31 的默认宏已经把 `slot` 设为 `SDMMC_HOST_SLOT_0`、引脚就是上表那 6 根，不需要手动填。
2. **DDR 模式**：S31 的 host 默认带 `SDMMC_HOST_FLAG_DDR`，但只接了 3 根线或卡不支持时会自动降级，不用管。
3. **`fsync()` 不能省**：只 `fclose()` 的话数据还在 FAT 缓存里，测出来的写速度会虚高好几倍。
4. **组件依赖**：`main/CMakeLists.txt` 里必须写 `PRIV_REQUIRES esp_driver_sdmmc sdmmc fatfs vfs esp_timer`，因为开了 `MINIMAL_BUILD ON`。
5. **不需要 `%f`**：IDF 默认 nano printf 不带浮点，所有速度都用整数 KB/s 打印。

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
