[English Version](./README.md)

# TEST_DEMO：SD 卡自检 + WS2812 结果指示

**适用板卡**：WeAct ESP32-S31-A 核心板（ESP32-S31-WROOM-3）

上电自动跑一遍 SD 卡自检，**结果直接用灯带颜色告诉你**：

| 灯带表现           | 含义           |
| -------------- | ------------ |
| 蓝色常亮           | 正在测试         |
| **彩色流动（彩虹跑动）** | SD 卡自检**通过** |
| **红色常亮**       | SD 卡自检**失败** |

不用接串口也能一眼看出板子 + 卡是否正常，适合产线/装配后快速验证。通过后灯带会一直跑彩虹，等于顺便当成一个正常工作的电源指示灯。

---

## 1. 接线

### WS2812（指示灯）

| 信号  | ESP32-S31  |
| --- | ---------- |
| DIN | **GPIO42** |
| VCC | 5 V（按灯珠规格） |
| GND | GND        |

### 按键（可选，重新自检）

| 信号  | ESP32-S31        |
| --- | ---------------- |
| 一端  | **GPIO43**（内部上拉） |
| 另一端 | GND              |

不接按键也能用，只是不能现场重测。

### SD 卡

S31 的 SDMMC **只能走固定 IOMUX 引脚**（没有 GPIO Matrix，不能像 SPI 那样随便改脚）：

| 信号  | 引脚     | 说明                  |
| --- | ------ | ------------------- |
| CLK | GPIO24 | 时钟                  |
| CMD | GPIO25 | 命令，需 10 k 上拉到 3.3 V |
| D0  | GPIO20 | 数据，需 10 k 上拉        |
| D1  | GPIO21 | 数据，需 10 k 上拉        |
| D2  | GPIO22 | 数据，需 10 k 上拉        |
| D3  | GPIO23 | 数据，需 10 k 上拉        |
| VDD | 3.3 V  | 卡座供电                |
| GND | GND    | 公共地                 |

> 只接了 CLK/CMD/D0 三根数据线时，把 `SD_BUS_WIDTH` 改成 `1`，否则 4 位初始化会失败。

---

## 2. 「通过」的判定标准

必须**全部**满足才算通过，任一步失败直接红灯：

1. FATFS 挂载成功（先试 40 MHz HS，失败自动退 20 MHz 再试一次）
2. 能创建并写入 64 KB 测试文件（含 `fsync`，确保真的落盘）
3. 读回后**逐字节校验**全部一致
4. 卸载成功

测试文件用完会删掉（`/sdcard/selftest.bin`），不在卡上留垃圾；也**不会格式化**你的卡，`format_if_mount_failed` 固定为 `false`。

---

## 3. 串口输出示例

通过的日志：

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

失败的日志会明确指出卡在哪一步，例如：

```
E (380) test_demo: SD 挂载失败: ESP_FAIL
E (380) test_demo: 文件系统无法识别: 卡可能不是 FAT32 (FATFS 不支持 exFAT)
E (390) test_demo: >>> 自检失败, 灯带红色
```

---

## 4. 为什么失败会红

常见原因按概率排序：

1. **卡不是 FAT32** —— FATFS 不支持 exFAT，64 GB 以上出厂默认 exFAT。用 DiskGenius / fat32format 转成 FAT32。
2. **缺上拉** —— CMD / D0–D3 没有 10 k 上拉到 3.3 V。板载 TF 座一般自带，排线外接的必须自己加。
3. **供电不足** —— 写卡瞬间电流可到 100 mA+，3.3 V 不稳会掉卡。USB 供电优先换短粗线。
4. **引脚没对上 / 虚焊** —— 核对上表 6 根线。
5. **卡没插好或卡本身坏了** —— 换张卡试。

日志里 `ESP_FAIL` 是文件系统层错误（能通信但读不懂 FAT），其他错误码是硬件层（时序/供电/接线）。

---

## 5. 可调参数

均在 `main/main.c` 顶部：

| 宏                   | 默认    | 作用                            |
| ------------------- | ----- | ----------------------------- |
| `WS2812_GPIO`       | 42    | 灯带数据脚                         |
| `WS2812_LED_NUM`    | 8     | 灯珠数量，按实际改                     |
| `WS2812_BRIGHTNESS` | 40    | 亮度 0–255，10 偏暗，40 室内清楚        |
| `BTN_GPIO`          | 43    | 重测按键                          |
| `BTN_RETEST_ENABLE` | 1     | 0 = 只上电测一次，按键不响应              |
| `SD_BUS_WIDTH`      | 4     | 只接 3 根数据线时改 1                 |
| `SD_FREQ_HS_KHZ`    | 40000 | 高速档频率，失败自动退 20 MHz            |
| `SD_TEST_SIZE`      | 64 KB | 自检读写的数据量                      |
| `RAINBOW_FRAME_MS`  | 10    | 通过后彩虹的帧间隔，10 ms ≈ 100 fps     |
| `RAINBOW_HUE_STEP`  | 2     | 每帧色相步进，越大流动越快（2 → 约 1.8 秒转一圈） |

改颜色：失败色在 `run_selftest()` 里的 `strip_show_rgb(255, 0, 0)`，参数是 **RGB**（函数内部转成 WS2812 要的 GRB 并乘亮度）。通过后的效果是 `strip_show_rainbow()` + `hsv2rgb()`，想要单向渐变、呼吸之类改那里即可。

---

## 6. 编译烧录

在仓库根目录执行：

```powershell
idf.py -C Software/04_TEST_DEMO build
idf.py -C Software/04_TEST_DEMO -p COMx flash monitor   # COM 口按实际改
```

> 工程内已带 `sdkconfig`，**不要再 `set-target`**，否则会 fullclean 重编全部目标。只有换新目标时才需要 `idf.py -C Software/04_TEST_DEMO set-target esp32s31`。

仓库内另附合并固件 `test_demo_merged_20261204.bin`（含 bootloader、分区表与 app），产线可直接用乐鑫 Flash Download Tool 烧到 `0x0`。

---

## 7. 实现要点

1. **WS2812 走新 RMT API**：`rmt_new_tx_channel` + `rmt_new_bytes_encoder`，10 MHz 分辨率、T0H/T1H = 0.3/0.9 µs，兼容 WS2812/B/SK6812。IDF 6.x 已删除 legacy RMT 驱动。
2. **颜色缩放**：`strip_show_rgb()` 内部按 `WS2812_BRIGHTNESS` 缩放，所以传满值 255 也能控制实际亮度。
3. **先蓝后彩虹/红**：测试期间给蓝色，避免上电瞬间就亮彩让人误判「已经通过」。
4. **主循环非阻塞**：按键改用「采样 + 消抖 + 按下沿」状态机，没有 `while` 等松手，所以按着键时彩虹也照常流动（之前用阻塞等待，按住会让动画停住）。
5. **自检不格式化**：`format_if_mount_failed = false`，宁可红灯也不清你的卡。
6. **`fsync()` 不能省**：只 `fclose()` 的话数据还在 FAT 缓存里，写成功不代表卡真的写进去了。
7. **组件依赖**：`main/CMakeLists.txt` 必须写 `PRIV_REQUIRES esp_driver_gpio esp_driver_rmt esp_timer esp_driver_sdmmc sdmmc fatfs vfs`，因为开了 `MINIMAL_BUILD ON`。
8. **`sdmmc_host_deinit()` 在 S31 上是无参函数**；换频率重试前必须调用，否则报 `INVALID_STATE`。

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
