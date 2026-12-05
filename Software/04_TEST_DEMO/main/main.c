/*
 * WeAct Studio Official Link
 * taobao: weactstudio.taobao.com
 * aliexpress: weactstudio.aliexpress.com
 * github: github.com/WeActStudio
 * gitee: gitee.com/WeAct-TC
 * blog: www.weact-tc.cn
 */

/*
 * ESP32-S31 自检 Demo：SD 卡测试 + WS2812 结果指示
 *
 * 硬件接线:
 *   GPIO42 -> WS2812 数据输入 (DIN)
 *   GPIO43 -> 按键, 内部上拉, 按下接 GND (可选, 用于重新测试)
 *   SD 卡 (S31 的 SDMMC 只能走固定 IOMUX 引脚, 不能用 GPIO Matrix 改):
 *     CLK=IO24  CMD=IO25  D0=IO20  D1=IO21  D2=IO22  D3=IO23
 *     CMD / D0~D3 各需 10k 上拉到 3.3V
 *
 * 行为:
 *   上电 -> 灯带蓝色 (测试中)
 *        -> SD 卡自检: 挂载 FATFS -> 写 64KB -> 读回逐字节校验 -> 删除临时文件 -> 卸载
 *        -> 全部通过: 灯带彩色流动 (彩虹沿灯带跑)
 *        -> 任一步失败: 灯带红色常亮
 *   按下按键 (IO43) -> 重新跑一遍自检, 颜色跟着更新
 *
 * 注意: 卡必须是 FAT32 (FATFS 不支持 exFAT)；4 位模式下 CMD/D0~D3 的 10k 上拉不能省。
 */

#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "driver/gpio.h"
#include "driver/rmt_encoder.h"
#include "driver/rmt_tx.h"
#include "driver/sdmmc_host.h"

#include "esp_check.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"

static const char *TAG = "test_demo";

/* ==================== 可调参数 ==================== */
/* WS2812 */
#define WS2812_GPIO         GPIO_NUM_42
#define WS2812_LED_NUM      8       /* 灯珠数量, 有几颗改几颗 */
#define WS2812_BRIGHTNESS   40      /* 亮度 0-255, 10=很暗, 40=室内清楚可见 */

/* 按键（可选，按下重新自检） */
#define BTN_GPIO            GPIO_NUM_43
#define BTN_DEBOUNCE_MS     20
#define BTN_RETEST_ENABLE   1       /* 0 = 只用上电那一次结果, 按键不响应 */

/* 通过后的彩色流动 */
#define RAINBOW_FRAME_MS    10      /* 每帧间隔, 10ms ≈ 100fps */
#define RAINBOW_HUE_STEP    2       /* 每帧色相步进(度), 越大流动越快 */

/* SD 卡自检 */
#define MOUNT_POINT                 "/sdcard"
#define SD_BUS_WIDTH                4       /* 只接 CLK/CMD/D0 时改成 1 */
#define SD_FREQ_HS_KHZ              40000   /* 高速档 40MHz, 失败自动退 20MHz */
#define SD_TEST_FILE                MOUNT_POINT "/selftest.bin"
#define SD_TEST_SIZE                (64 * 1024)     /* 自检读写的数据量 */
#define SD_TEST_CHUNK               (8 * 1024)
/* ================================================= */

/* WS2812 时序: RMT 分辨率 10MHz, 1 tick = 0.1us */
#define RMT_RESOLUTION_HZ   10000000
#define WS2812_T0H_TICKS    3       /* 0.3us */
#define WS2812_T0L_TICKS    9       /* 0.9us */
#define WS2812_T1H_TICKS    9       /* 0.9us */
#define WS2812_T1L_TICKS    3       /* 0.3us */
#define WS2812_RESET_US     80      /* >50us 低电平用于锁存 */

static rmt_channel_handle_t s_tx_chan = NULL;
static rmt_encoder_handle_t s_bytes_encoder = NULL;
static uint8_t s_strip_buf[WS2812_LED_NUM * 3];

/* ==================== WS2812 ==================== */

static esp_err_t ws2812_init(void)
{
    ESP_LOGI(TAG, "初始化 WS2812: GPIO%d, %d 颗灯珠", WS2812_GPIO, WS2812_LED_NUM);

    rmt_tx_channel_config_t chan_cfg = {
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .gpio_num = WS2812_GPIO,
        .mem_block_symbols = 48,
        .resolution_hz = RMT_RESOLUTION_HZ,
        .trans_queue_depth = 4,
        .flags.invert_out = false,
        .flags.with_dma = false,
    };
    ESP_RETURN_ON_ERROR(rmt_new_tx_channel(&chan_cfg, &s_tx_chan), TAG, "创建 RMT TX 通道失败");

    /* bit0: 短高 + 长低; bit1: 长高 + 短低 */
    rmt_bytes_encoder_config_t enc_cfg = {
        .bit0 = {
            .level0 = 1, .duration0 = WS2812_T0H_TICKS,
            .level1 = 0, .duration1 = WS2812_T0L_TICKS,
        },
        .bit1 = {
            .level0 = 1, .duration0 = WS2812_T1H_TICKS,
            .level1 = 0, .duration1 = WS2812_T1L_TICKS,
        },
        .flags.msb_first = 1,
    };
    ESP_RETURN_ON_ERROR(rmt_new_bytes_encoder(&enc_cfg, &s_bytes_encoder), TAG, "创建字节编码器失败");
    ESP_RETURN_ON_ERROR(rmt_enable(s_tx_chan), TAG, "使能 RMT 通道失败");

    return ESP_OK;
}

static void strip_flush(void)
{
    rmt_transmit_config_t tx_cfg = {
        .loop_count = 0,
        .flags.eot_level = 0,
    };
    ESP_ERROR_CHECK(rmt_transmit(s_tx_chan, s_bytes_encoder, s_strip_buf, sizeof(s_strip_buf), &tx_cfg));
    ESP_ERROR_CHECK(rmt_tx_wait_all_done(s_tx_chan, 1000));
    esp_rom_delay_us(WS2812_RESET_US);
}

/* 整条灯带显示同一颜色（按 WS2812_BRIGHTNESS 缩放） */
static void strip_show_rgb(uint8_t r, uint8_t g, uint8_t b)
{
    const uint8_t rs = (uint8_t)((r * WS2812_BRIGHTNESS) / 255);
    const uint8_t gs = (uint8_t)((g * WS2812_BRIGHTNESS) / 255);
    const uint8_t bs = (uint8_t)((b * WS2812_BRIGHTNESS) / 255);

    for (int i = 0; i < WS2812_LED_NUM; i++) {
        /* WS2812 数据顺序是 GRB, 不是 RGB */
        s_strip_buf[i * 3 + 0] = gs;
        s_strip_buf[i * 3 + 1] = rs;
        s_strip_buf[i * 3 + 2] = bs;
    }
    strip_flush();
}

/* HSV 转 RGB, h: 0-359, s/v: 0-255 */
static void hsv2rgb(uint32_t h, uint8_t s, uint8_t v, uint8_t *r, uint8_t *g, uint8_t *b)
{
    const uint8_t region = (uint8_t)(h / 60);
    const uint8_t rem = (uint8_t)(((h - (uint32_t)region * 60) * 255) / 60);

    const uint8_t p = (uint8_t)((v * (255 - s)) / 255);
    const uint8_t q = (uint8_t)((v * (255 - ((s * rem) / 255))) / 255);
    const uint8_t t = (uint8_t)((v * (255 - ((s * (255 - rem)) / 255))) / 255);

    switch (region) {
    case 0:  *r = v; *g = t; *b = p; break;
    case 1:  *r = q; *g = v; *b = p; break;
    case 2:  *r = p; *g = v; *b = t; break;
    case 3:  *r = p; *g = q; *b = v; break;
    case 4:  *r = t; *g = p; *b = v; break;
    default: *r = v; *g = p; *b = q; break;
    }
}

/* 彩虹: 每颗灯珠按相位差分布, 形成沿灯带流动的效果（通过时的指示） */
static void strip_show_rainbow(uint32_t hue_base)
{
    const uint32_t step = 360 / WS2812_LED_NUM;

    for (int i = 0; i < WS2812_LED_NUM; i++) {
        uint8_t r, g, b;
        hsv2rgb((hue_base + (uint32_t)i * step) % 360, 255, WS2812_BRIGHTNESS, &r, &g, &b);
        /* WS2812 数据顺序是 GRB */
        s_strip_buf[i * 3 + 0] = g;
        s_strip_buf[i * 3 + 1] = r;
        s_strip_buf[i * 3 + 2] = b;
    }
    strip_flush();
}

/* ==================== SD 卡自检 ==================== */

/* 可复现图样: 同一偏移永远得到同一字节, 读回时才能逐字节比对 */
static inline uint8_t pattern_byte(size_t idx)
{
    return (uint8_t)((idx * 31u + 7u) & 0xFFu);
}

static void fill_pattern(uint8_t *buf, size_t len, size_t base)
{
    for (size_t i = 0; i < len; i++) {
        buf[i] = pattern_byte(base + i);
    }
}

/* 挂载: 先 40MHz HS, 失败退 20MHz */
static esp_err_t mount_card(sdmmc_card_t **out_card)
{
    esp_vfs_fat_sdmmc_mount_config_t mount_cfg = {
        .format_if_mount_failed = false,     /* 自检不格式化, 免得清掉卡里的数据 */
        .max_files = 5,
        .allocation_unit_size = 16 * 1024,
    };

    const int freqs[] = { SD_FREQ_HS_KHZ, SDMMC_FREQ_DEFAULT };
    esp_err_t last_err = ESP_FAIL;

    for (size_t attempt = 0; attempt < sizeof(freqs) / sizeof(freqs[0]); attempt++) {
        sdmmc_host_t host = SDMMC_HOST_DEFAULT();
        host.max_freq_khz = freqs[attempt];

        sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
        slot.width = SD_BUS_WIDTH;
        slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;

        ESP_LOGI(TAG, "挂载 SD: %d MHz, %d 位总线", freqs[attempt] / 1000, SD_BUS_WIDTH);
        last_err = esp_vfs_fat_sdmmc_mount(MOUNT_POINT, &host, &slot, &mount_cfg, out_card);
        if (last_err == ESP_OK) {
            return ESP_OK;
        }

        ESP_LOGW(TAG, "%d MHz 挂载失败: %s", freqs[attempt] / 1000, esp_err_to_name(last_err));
        *out_card = NULL;
        sdmmc_host_deinit();    /* 换频率重试前必须反初始化 */
    }

    return last_err;
}

/* 写自检文件（带 fsync，确保真的落到卡上） */
static esp_err_t sd_write_test_file(const char *path, size_t total)
{
    FILE *f = fopen(path, "wb");
    if (f == NULL) {
        ESP_LOGE(TAG, "创建测试文件失败: errno=%d", errno);
        return ESP_FAIL;
    }

    uint8_t *buf = malloc(SD_TEST_CHUNK);
    if (buf == NULL) {
        fclose(f);
        return ESP_ERR_NO_MEM;
    }

    esp_err_t err = ESP_OK;
    size_t done = 0;
    while (done < total) {
        size_t n = total - done;
        if (n > SD_TEST_CHUNK) {
            n = SD_TEST_CHUNK;
        }
        fill_pattern(buf, n, done);
        if (fwrite(buf, 1, n, f) != n) {
            ESP_LOGE(TAG, "写入失败: 已写 %u 字节, errno=%d", (unsigned)done, errno);
            err = ESP_FAIL;
            break;
        }
        done += n;
    }

    if (err == ESP_OK) {
        if (fflush(f) != 0 || fsync(fileno(f)) != 0) {
            ESP_LOGE(TAG, "刷盘失败: errno=%d", errno);
            err = ESP_FAIL;
        }
    }

    fclose(f);
    free(buf);
    return err;
}

/* 读回逐字节校验 */
static esp_err_t sd_verify_test_file(const char *path, size_t total)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        ESP_LOGE(TAG, "读测试文件失败: errno=%d", errno);
        return ESP_FAIL;
    }

    uint8_t *buf = malloc(SD_TEST_CHUNK);
    if (buf == NULL) {
        fclose(f);
        return ESP_ERR_NO_MEM;
    }

    esp_err_t err = ESP_OK;
    size_t done = 0;
    while (done < total) {
        size_t n = total - done;
        if (n > SD_TEST_CHUNK) {
            n = SD_TEST_CHUNK;
        }
        if (fread(buf, 1, n, f) != n) {
            ESP_LOGE(TAG, "读取失败: 已读 %u 字节, errno=%d", (unsigned)done, errno);
            err = ESP_FAIL;
            break;
        }
        for (size_t i = 0; i < n; i++) {
            if (buf[i] != pattern_byte(done + i)) {
                ESP_LOGE(TAG, "数据校验失败: 偏移 %u 期望 0x%02X 实际 0x%02X",
                         (unsigned)(done + i), pattern_byte(done + i), buf[i]);
                err = ESP_FAIL;
                break;
            }
        }
        if (err != ESP_OK) {
            break;
        }
        done += n;
    }

    fclose(f);
    free(buf);
    return err;
}

/* 完整自检: 挂载 -> 写 -> 读校验 -> 删临时文件 -> 卸载 */
static esp_err_t sd_self_test(void)
{
    sdmmc_card_t *card = NULL;
    esp_err_t err = mount_card(&card);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "SD 挂载失败: %s", esp_err_to_name(err));
        if (err == ESP_FAIL) {
            ESP_LOGE(TAG, "文件系统无法识别: 卡可能不是 FAT32 (FATFS 不支持 exFAT)");
        } else {
            ESP_LOGE(TAG, "硬件层错误: 查 3.3V 供电 / CMD 与 D0~D3 的 10k 上拉 / 引脚焊接");
        }
        return err;
    }

    ESP_LOGI(TAG, "挂载成功");
    sdmmc_card_print_info(stdout, card);

    err = sd_write_test_file(SD_TEST_FILE, SD_TEST_SIZE);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "写入 %u KB 完成，开始读回校验", (unsigned)(SD_TEST_SIZE / 1024));
        err = sd_verify_test_file(SD_TEST_FILE, SD_TEST_SIZE);
        if (err == ESP_OK) {
            ESP_LOGI(TAG, "读写校验通过");
        }
    } else {
        ESP_LOGE(TAG, "写入阶段失败");
    }

    /* 清理自己建的临时文件，不在卡上留垃圾 */
    unlink(SD_TEST_FILE);

    const esp_err_t unmount_err = esp_vfs_fat_sdcard_unmount(MOUNT_POINT, card);
    if (unmount_err != ESP_OK) {
        ESP_LOGW(TAG, "卸载失败: %s", esp_err_to_name(unmount_err));
    }

    return err;
}

/* ==================== 按键 ==================== */

static esp_err_t button_init(void)
{
    gpio_config_t cfg = {
        .pin_bit_mask = 1ULL << BTN_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    return gpio_config(&cfg);
}

/* 自检结果: true = 通过(彩色流动), false = 失败(红色常亮) */
static bool s_sd_ok = false;
static uint32_t s_hue = 0;              /* 彩虹当前基色相 */
static int64_t s_last_frame_ms = 0;

/* 跑一次自检并更新灯色：测试中蓝 -> 通过彩色流动 / 失败红色常亮 */
static void run_selftest(void)
{
    ESP_LOGI(TAG, "===== 开始自检 =====");
    strip_show_rgb(0, 0, 255);          /* 蓝: 测试中 */

    s_sd_ok = (sd_self_test() == ESP_OK);
    if (s_sd_ok) {
        ESP_LOGI(TAG, ">>> 自检通过, 灯带彩色流动");
        s_hue = 0;
        strip_show_rainbow(s_hue);
    } else {
        ESP_LOGE(TAG, ">>> 自检失败, 灯带红色常亮");
        strip_show_rgb(255, 0, 0);
    }

    s_last_frame_ms = esp_timer_get_time() / 1000;
    ESP_LOGI(TAG, "===== 自检结束, 按 IO%d 可重测 =====", BTN_GPIO);
}

void app_main(void)
{
    ESP_ERROR_CHECK(ws2812_init());
#if BTN_RETEST_ENABLE
    ESP_ERROR_CHECK(button_init());
#endif

    run_selftest();

#if BTN_RETEST_ENABLE
    bool raw_last = true;           /* 上拉, 未按下为高 */
    bool pressed = false;           /* 消抖后的稳定状态 */
    bool prev_pressed = false;      /* 上一轮状态, 用于取按下沿 */
    int64_t raw_change_ms = esp_timer_get_time() / 1000;
#endif

    while (1) {
        const int64_t now_ms = esp_timer_get_time() / 1000;

#if BTN_RETEST_ENABLE
        /* ----- 按键采样 + 消抖（非阻塞，彩流不会停） ----- */
        const bool raw = (gpio_get_level(BTN_GPIO) == 0);   /* 按下接地 -> 低电平 */
        if (raw != raw_last) {
            raw_last = raw;
            raw_change_ms = now_ms;
        } else if (raw != pressed && (now_ms - raw_change_ms) >= BTN_DEBOUNCE_MS) {
            pressed = raw;
        }

        /* 按下沿触发一次，长按不会反复触发 */
        if (pressed && !prev_pressed) {
            ESP_LOGI(TAG, "按键触发, 重新自检");
            run_selftest();
            raw_last = (gpio_get_level(BTN_GPIO) != 0);
            raw_change_ms = esp_timer_get_time() / 1000;
            pressed = (gpio_get_level(BTN_GPIO) == 0);
        }
        prev_pressed = pressed;
#endif

        /* ----- 通过后: 每 RAINBOW_FRAME_MS 推进一帧，彩虹沿灯带流动 ----- */
        if (s_sd_ok && (now_ms - s_last_frame_ms) >= RAINBOW_FRAME_MS) {
            s_last_frame_ms = now_ms;
            s_hue = (s_hue + RAINBOW_HUE_STEP) % 360;
            strip_show_rainbow(s_hue);
        }

        vTaskDelay(pdMS_TO_TICKS(5));
    }
}
