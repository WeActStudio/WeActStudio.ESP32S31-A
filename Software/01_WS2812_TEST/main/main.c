/*
 * WeAct Studio Official Link
 * taobao: weactstudio.taobao.com
 * aliexpress: weactstudio.aliexpress.com
 * github: github.com/WeActStudio
 * gitee: gitee.com/WeAct-TC
 * blog: www.weact-tc.cn
 */

/*
 * ESP32-S31 WS2812：按键切色 + 3 秒后自动流动
 *
 * 硬件接线:
 *   GPIO42  -> WS2812 数据输入 (DIN)
 *   GPIO43  -> 按键, 内部上拉, 按下接 GND (低电平有效)
 *   GND     -> WS2812 GND / 按键另一端
 *   5V/3.3V -> WS2812 VCC (按灯珠规格, 灯多时建议独立 5V 供电并共地)
 *
 * 行为:
 *   每按一次按键 -> 整条灯带切换为下一个固定颜色(红->橙->黄->绿->青->蓝->紫->循环)
 *   该颜色保持 3 秒, 3 秒后自动恢复彩虹流动
 *   保持期间再按 -> 立即切到下一个颜色并重新计时 3 秒
 *
 * 驱动方式: 新 RMT TX API (driver/rmt_tx.h), ESP-IDF 6.x 已移除 legacy RMT
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "driver/gpio.h"
#include "driver/rmt_encoder.h"
#include "driver/rmt_tx.h"

#include "esp_check.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"

static const char *TAG = "s31_led";

/* ==================== 可调参数 ==================== */
#define WS2812_GPIO         GPIO_NUM_42
#define WS2812_LED_NUM      8       /* 灯珠数量, 有几颗改几颗 */
#define WS2812_BRIGHTNESS   10      /* 亮度 0-255, 10 = 很暗(夜间/桌面用), 40-80 室内适中 */
#define BTN_GPIO            GPIO_NUM_43
#define BTN_DEBOUNCE_MS     20      /* 按键消抖时间 */
#define HOLD_DURATION_MS    3000    /* 固定颜色保持时长, 到时自动恢复流动 */
#define FRAME_INTERVAL_MS   10      /* 流动刷新间隔, 10ms ≈ 100fps */
#define HUE_STEP            2       /* 每帧色相步进(度), 越大流动越快 */
/* ================================================= */

/* WS2812 时序: RMT 分辨率 10MHz, 1 tick = 0.1us */
#define RMT_RESOLUTION_HZ   10000000
#define WS2812_T0H_TICKS    3       /* 0.3us */
#define WS2812_T0L_TICKS    9       /* 0.9us */
#define WS2812_T1H_TICKS    9       /* 0.9us */
#define WS2812_T1L_TICKS    3       /* 0.3us */
#define WS2812_RESET_US     80      /* >50us 低电平用于锁存 */

/* 七种固定颜色, 用色相(0-359)表示: 红 橙 黄 绿 青 蓝 紫 */
static const uint16_t kSolidHues[] = { 0, 30, 55, 120, 180, 240, 285 };
static const char *kSolidNames[] = { "红", "橙", "黄", "绿", "青", "蓝", "紫" };
#define SOLID_COUNT (sizeof(kSolidHues) / sizeof(kSolidHues[0]))

static rmt_channel_handle_t s_tx_chan = NULL;
static rmt_encoder_handle_t s_bytes_encoder = NULL;
static uint8_t s_strip_buf[WS2812_LED_NUM * 3];

/* WS2812 用 RMT 发送字节流: 每 bit 由一高一低两个电平段组成 */
static esp_err_t ws2812_init(void)
{
    ESP_LOGI(TAG, "初始化 RMT: GPIO%d, %d 颗灯珠", WS2812_GPIO, WS2812_LED_NUM);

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

/* 把 s_strip_buf 推给灯带 */
static void strip_flush(void)
{
    rmt_transmit_config_t tx_cfg = {
        .loop_count = 0,
        .flags.eot_level = 0,
    };
    ESP_ERROR_CHECK(rmt_transmit(s_tx_chan, s_bytes_encoder, s_strip_buf, sizeof(s_strip_buf), &tx_cfg));
    ESP_ERROR_CHECK(rmt_tx_wait_all_done(s_tx_chan, 1000));
    esp_rom_delay_us(WS2812_RESET_US);   /* 拉低锁存, 否则最后一颗会闪 */
}

/* 整条灯带显示同一颜色 */
static void strip_show_solid(uint32_t hue)
{
    uint8_t r, g, b;
    hsv2rgb(hue % 360, 255, WS2812_BRIGHTNESS, &r, &g, &b);

    for (int i = 0; i < WS2812_LED_NUM; i++) {
        /* WS2812 数据顺序是 GRB, 不是 RGB */
        s_strip_buf[i * 3 + 0] = g;
        s_strip_buf[i * 3 + 1] = r;
        s_strip_buf[i * 3 + 2] = b;
    }
    strip_flush();
}

/* 彩虹: 每颗灯珠按相位差分布, 形成沿灯带流动的效果 */
static void strip_show_rainbow(uint32_t hue_base)
{
    const uint32_t step = 360 / WS2812_LED_NUM;

    for (int i = 0; i < WS2812_LED_NUM; i++) {
        uint8_t r, g, b;
        hsv2rgb((hue_base + (uint32_t)i * step) % 360, 255, WS2812_BRIGHTNESS, &r, &g, &b);
        s_strip_buf[i * 3 + 0] = g;
        s_strip_buf[i * 3 + 1] = r;
        s_strip_buf[i * 3 + 2] = b;
    }
    strip_flush();
}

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

void app_main(void)
{
    ESP_ERROR_CHECK(button_init());
    ESP_ERROR_CHECK(ws2812_init());

    uint32_t hue = 0;
    strip_show_rainbow(hue);
    ESP_LOGI(TAG, "就绪: 按一次切换一个颜色并保持 %d ms, 到时自动恢复彩虹流动", HOLD_DURATION_MS);

    int64_t last_frame_ms = esp_timer_get_time() / 1000;

    int next_idx = 0;           /* 下一次按键要显示的颜色序号, 跨超时保持连续 */
    int showing_idx = -1;       /* >=0: 正在显示固定颜色; -1: 彩虹流动中 */
    int64_t hold_until_ms = 0;  /* 固定颜色的到期时刻 */

    bool raw_last = false;      /* 去抖前的原始电平 */
    bool pressed = false;       /* 去抖后的稳定状态 */
    bool prev_pressed = false;  /* 上一轮的稳定状态, 用于取按下沿 */
    int64_t raw_change_ms = last_frame_ms;

    while (1) {
        const int64_t now_ms = esp_timer_get_time() / 1000;

        /* ---------- 按键采样 + 消抖 ---------- */
        const bool raw = (gpio_get_level(BTN_GPIO) == 0);   /* 按下接地 -> 低电平 */
        if (raw != raw_last) {
            raw_last = raw;
            raw_change_ms = now_ms;
        } else if (raw != pressed && (now_ms - raw_change_ms) >= BTN_DEBOUNCE_MS) {
            pressed = raw;
        }

        /* ---------- 按下沿: 切下一个颜色, 重新计 3 秒 ---------- */
        if (pressed && !prev_pressed) {
            showing_idx = next_idx;
            next_idx = (next_idx + 1) % SOLID_COUNT;

            hue = kSolidHues[showing_idx];
            hold_until_ms = now_ms + HOLD_DURATION_MS;
            strip_show_solid(hue);

            ESP_LOGI(TAG, "切换到 %s, 保持 %d ms", kSolidNames[showing_idx], HOLD_DURATION_MS);
        }
        prev_pressed = pressed;

        /* ---------- 保持期结束: 从当前色相接着流动, 不跳变 ---------- */
        if (showing_idx >= 0 && now_ms >= hold_until_ms) {
            showing_idx = -1;
            last_frame_ms = now_ms;
            ESP_LOGI(TAG, "保持结束, 恢复彩虹流动");
        }

        /* ---------- 流动模式刷新 ---------- */
        if (showing_idx < 0 && (now_ms - last_frame_ms) >= FRAME_INTERVAL_MS) {
            last_frame_ms = now_ms;
            hue = (hue + HUE_STEP) % 360;
            strip_show_rainbow(hue);
        }

        vTaskDelay(pdMS_TO_TICKS(5));
    }
}
