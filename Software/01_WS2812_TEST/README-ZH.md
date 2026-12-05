[English Version](./README.md)

# S31 WS2812 按键切色（红橙黄绿青蓝紫）

**适用板卡**：WeAct ESP32-S31-A 核心板（ESP32-S31-WROOM-3）

ESP32-S31 上的 WS2812 灯带 Demo：平时彩虹流动，每按一次按键切换一个固定颜色并保持 3 秒，3 秒后自动恢复流动。

---

## 1. 硬件接线

| 信号         | ESP32-S31   | 说明                      |
| ---------- | ----------- | ----------------------- |
| WS2812 DIN | **GPIO42**  | 数据输入，接灯带 DIN（不是 DOUT）   |
| 按键         | **GPIO43**  | 内部上拉，另一端接 GND，按下为低电平    |
| WS2812 VCC | 5 V 或 3.3 V | 按灯珠规格；灯多时用独立 5 V 电源     |
| 共地         | GND         | 外部电源必须与 ESP32 共地，否则数据乱序 |

---

## 2. 编译烧录

在仓库根目录执行：

```powershell
idf.py -C Software/01_WS2812_TEST build
idf.py -C Software/01_WS2812_TEST -p COMx flash monitor   # COM 口按实际改
```

> 工程内已带 `sdkconfig`，**不要再 `set-target`**，否则会 fullclean 重编全部 500+ 目标。只有换新目标时才需要 `idf.py -C Software/01_WS2812_TEST set-target esp32s31`。

仓库内另附合并固件 `ws2812_test_merged_20261204.bin`（含 bootloader、分区表与 app），可用乐鑫 Flash Download Tool 直接烧到 `0x0`，不想搭环境时可用。

---

## 3. 行为说明

| 状态     | 表现                                          |
| ------ | ------------------------------------------- |
| 上电     | 彩虹沿灯带流动（8 颗按 45° 相位差分布）                     |
| 按一次按键  | 整条灯带切成下一个固定色：红 → 橙 → 黄 → 绿 → 青 → 蓝 → 紫 → 红… |
| 切色后    | 该颜色保持 **3 秒**，期间不刷新                         |
| 3 秒到   | 自动恢复彩虹流动，从该颜色的色相接着走，不会跳色                    |
| 保持期间再按 | 立刻切下一个颜色，并重新计 3 秒                           |

两个细节：

- 颜色序号跨超时连续，不会因为 3 秒到期而重置回红色。连按 8 次正好绕一圈。
- 按键是**按下沿触发**（按下的瞬间切一次），长按不会连跳；带 20 ms 消抖，抖动不会误触发。

---

## 4. 可调参数

均在 `main/main.c` 顶部：

| 宏                   | 默认   | 作用                                    |
| ------------------- | ---- | ------------------------------------- |
| `WS2812_GPIO`       | 42   | 数据引脚                                  |
| `WS2812_LED_NUM`    | 8    | 灯珠数量，**有几颗改几颗**                       |
| `WS2812_BRIGHTNESS` | 10   | 亮度 0–255，10 已是很暗（夜间/桌面），40–80 室内适中    |
| `BTN_GPIO`          | 43   | 按键引脚                                  |
| `BTN_DEBOUNCE_MS`   | 20   | 消抖时间                                  |
| `HOLD_DURATION_MS`  | 3000 | 固定颜色保持时长                              |
| `FRAME_INTERVAL_MS` | 10   | 流动刷新间隔，10 ms ≈ 100 fps                |
| `HUE_STEP`          | 2    | 每帧色相步进，越大流动越快（10 ms × 2° 时约 1.8 秒转一圈） |

颜色本身在 `kSolidHues[]` 里用色相表示（0 红、30 橙、55 黄、120 绿、180 青、240 蓝、285 紫），想调色或加减颜色改这个数组，`kSolidNames[]` 同步改就能在日志里看到正确名字。

---

## 5. 实现要点

1. **新 RMT API**（`driver/rmt_tx.h` + `rmt_new_bytes_encoder`）。ESP-IDF 6.x 已彻底移除 legacy 的 `driver/rmt.h`，网上大量 v4/v5 教程里的 `rmt_config()`、`rmt_write_items()` 在这里编译不过。
2. **组件依赖要显式写**：v6 的 `driver` 伞组件已不含 GPIO/RMT 头，`main/CMakeLists.txt` 里必须 `PRIV_REQUIRES esp_driver_gpio esp_driver_rmt esp_timer`。
3. **分辨率 10 MHz**（1 tick = 0.1 µs），时序 T0H/T1H = 0.3/0.9 µs，与官方 `led_strip` 组件一致，兼容 WS2812 / WS2812B / SK6812。
4. **数据顺序是 GRB**，不是 RGB。写成 RGB 会红绿互换。
5. **发送后必须等低电平 > 50 µs 锁存**，否则最后一颗灯珠会闪或显示错位。代码用 `esp_rom_delay_us(80)`。
6. 每帧发完调用 `rmt_tx_wait_all_done` 再发下一帧，避免上一帧没出完就被覆盖。

---

## 6. 编译卡住怎么办

Windows 上并行编译到尾声偶发挂起（`build\.ninja_lock` 残留、进程 CPU 归零）。处理：

```powershell
# 中断后清理
Remove-Item build\.ninja_lock -Force
cd build
ninja -j1
```

单线程收尾通常一分钟内完成。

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
