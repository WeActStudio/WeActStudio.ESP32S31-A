/*
 * WeAct Studio Official Link
 * taobao: weactstudio.taobao.com
 * aliexpress: weactstudio.aliexpress.com
 * github: github.com/WeActStudio
 * gitee: gitee.com/WeAct-TC
 * blog: www.weact-tc.cn
 */

/*
 * ESP32-S31 UART0 测试：串口持续输出 "WeAct Test"，收到数据就换一种灯色
 *
 * 硬件接线:
 *   UART0 (S31 的 UART0 走固定 IOMUX，不能用 GPIO Matrix 改到别的脚):
 *     GPIO58 (U0TXD) -> USB-TTL 模块的 RXD
 *     GPIO59 (U0RXD) <- USB-TTL 模块的 TXD
 *     GND            --  USB-TTL 模块的 GND  (必须共地)
 *   GPIO42 -> WS2812 数据输入 (DIN)
 *
 * 行为:
 *   上电            -> 灯带显示第一种颜色(红)
 *   每 500ms        -> 串口输出一行 "WeAct Test"
 *   串口收到数据    -> 灯带切到下一种颜色(红/橙/黄/绿/青/蓝/紫 循环)，
 *                      同时把收到的内容原样回显，方便确认收发都通
 *
 * 说明:
 *   同一串数据(比如敲一行回车)中间不断开，只算一次，只换一次颜色；
 *   停顿超过 RX_BURST_GAP_MS 再发，才算新的一次。
 */

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "driver/gpio.h"
#include "driver/rmt_encoder.h"
#include "driver/rmt_tx.h"
#include "driver/uart.h"
#include "driver/uart_vfs.h"

#include "esp_check.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"

static const char *TAG = "uart_test";

/* ==================== 可调参数 ==================== */

/* UART0 */
#define UART_PORT               UART_NUM_0
#define UART_TX_GPIO            GPIO_NUM_58     /* U0TXD, 接串口工具的 RXD */
#define UART_RX_GPIO            GPIO_NUM_59     /* U0RXD, 接串口工具的 TXD */
#define UART_BAUD_RATE          115200
#define UART_TX_INTERVAL_MS     500             /* 多久输出一次 "WeAct Test" */
#define UART_RX_BURST_GAP_MS    100             /* 超过这么久没新数据，下次算新的一帧 */
#define UART_RX_BUF_SIZE        256

/* WS2812 */
#define WS2812_GPIO             GPIO_NUM_42
#define WS2812_LED_NUM          8               /* 灯珠数量, 有几颗改几颗 */
#define WS2812_BRIGHTNESS       20              /* 亮度 0-255, 10=很暗, 40=室内很亮 */

/* ================================================= */

/* WS2812 时序: RMT 分辨率 10MHz, 1 tick = 0.1us */
#define RMT_RESOLUTION_HZ       10000000
#define WS2812_T0H_TICKS        3               /* 0.3us */
#define WS2812_T0L_TICKS        9               /* 0.9us */
#define WS2812_T1H_TICKS        9               /* 0.9us */
#define WS2812_T1L_TICKS        3               /* 0.3us */
#define WS2812_RESET_US         80              /* >50us 低电平用于锁存 */

#define TX_LINE                 "WeAct Test\r\n"
#define BOOT_LINE               "\r\n[WeAct] ESP32-S31 UART0 test\r\n"

/* 七种颜色: HSV 色相(度) + 名字, 顺序即切换顺序 */
static const uint32_t kSolidHues[] = { 0, 30, 55, 120, 180, 240, 285 };
static const char *kColorNames[] = { "RED", "ORANGE", "YELLOW", "GREEN", "CYAN", "BLUE", "VIOLET" };
#define COLOR_COUNT (sizeof(kSolidHues) / sizeof(kSolidHues[0]))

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

/* 整条灯带显示同一颜色 */
static void strip_show_hue(uint32_t hue)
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

/* ==================== UART0 ==================== */

static esp_err_t uart_init(void)
{
    const uart_config_t cfg = {
        .baud_rate = UART_BAUD_RATE,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    ESP_RETURN_ON_ERROR(uart_param_config(UART_PORT, &cfg), TAG, "配置 UART 失败");
    ESP_RETURN_ON_ERROR(uart_set_pin(UART_PORT, UART_TX_GPIO, UART_RX_GPIO,
                                     UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE),
                        TAG, "绑定 UART 引脚失败");
    ESP_RETURN_ON_ERROR(uart_driver_install(UART_PORT, UART_RX_BUF_SIZE * 2, 0, 0, NULL, 0),
                        TAG, "安装 UART 驱动失败");

    /* 让 printf / ESP_LOG 也走这个驱动，避免和 uart_read_bytes 争用同一个 UART0 */
    uart_vfs_dev_use_driver(UART_PORT);

    ESP_LOGI(TAG, "UART0 就绪: %d bps, TX=IO%d, RX=IO%d",
             UART_BAUD_RATE, UART_TX_GPIO, UART_RX_GPIO);
    return ESP_OK;
}

/* 把收到的内容回显出去, 不可见字符用 '.' 代替 */
static void echo_rx(const uint8_t *data, int len, const char *color_name)
{
    char line[UART_RX_BUF_SIZE + 32];
    int pos = snprintf(line, sizeof(line), "RX(%d) -> %s | ", len, color_name);

    for (int i = 0; i < len && pos < (int)sizeof(line) - 4; i++) {
        line[pos++] = (data[i] >= 32 && data[i] < 127) ? (char)data[i] : '.';
    }
    line[pos++] = '\r';
    line[pos++] = '\n';

    uart_write_bytes(UART_PORT, line, pos);
}

void app_main(void)
{
    ESP_ERROR_CHECK(ws2812_init());
    ESP_ERROR_CHECK(uart_init());

    size_t color_idx = 0;
    strip_show_hue(kSolidHues[color_idx]);      /* 上电先亮第一种颜色 */
    uart_write_bytes(UART_PORT, BOOT_LINE, strlen(BOOT_LINE));

    uint8_t rx_buf[UART_RX_BUF_SIZE];
    int64_t next_tx_ms = esp_timer_get_time() / 1000;
    int64_t rx_busy_until_ms = 0;               /* 一帧数据的结束时间, 用于判断是否是新的一帧 */

    while (1) {
        const int64_t now_ms = esp_timer_get_time() / 1000;

        /* ----- 定时输出 "WeAct Test" ----- */
        if (now_ms >= next_tx_ms) {
            next_tx_ms = now_ms + UART_TX_INTERVAL_MS;
            uart_write_bytes(UART_PORT, TX_LINE, strlen(TX_LINE));
        }

        /* ----- 收到数据: 换一种颜色 ----- */
        const int n = uart_read_bytes(UART_PORT, rx_buf, sizeof(rx_buf), 0);
        if (n > 0) {
            /* 同一帧里陆续到达的字节不重复换色 */
            if (now_ms >= rx_busy_until_ms) {
                color_idx = (color_idx + 1) % COLOR_COUNT;
                strip_show_hue(kSolidHues[color_idx]);
                echo_rx(rx_buf, n, kColorNames[color_idx]);
            }
            rx_busy_until_ms = now_ms + UART_RX_BURST_GAP_MS;
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }
}
