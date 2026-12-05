/*
 * WeAct Studio Official Link
 * taobao: weactstudio.taobao.com
 * aliexpress: weactstudio.aliexpress.com
 * github: github.com/WeActStudio
 * gitee: gitee.com/WeAct-TC
 * blog: www.weact-tc.cn
 */

/*
 * ESP32-S31 SD 卡测试（SDMMC 4 位模式 + FATFS）
 *
 * 硬件接线（S31 的 SDMMC 只能走固定 IOMUX 引脚，不能用 GPIO Matrix 随意改）:
 *   CLK  -> GPIO24
 *   CMD  -> GPIO25
 *   D0   -> GPIO20
 *   D1   -> GPIO21
 *   D2   -> GPIO22
 *   D3   -> GPIO23
 *   VDD  -> 3.3V      GND -> GND
 *   板上必须给 CMD/D0~D3 各接 10k 上拉到 3.3V（内部上拉仅调试用，长线会失败）
 *
 * 测试内容:
 *   1. 挂载 FATFS（先 40MHz HS，失败自动降到 20MHz 重试）
 *   2. 打印卡信息（型号 / 容量 / 总线宽度 / 实际频率）
 *   3. 列出根目录，并把根目录里文件的内容打印出来（文本按行，二进制给十六进制）
 *   4. 顺序写 4MB + 读回逐字节校验
 *   5. 小文件写 20 个 × 16KB，测小文件吞吐
 *   6. 打印分区容量与剩余空间
 *
 * 注意: exFAT/NTFS 卡 FATFS 挂不上，必须先格式化成 FAT32。
 *       把 SD_FORMAT_IF_MOUNT_FAILED 改成 1 可让程序自动格式化（会清空整张卡）。
 */

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "driver/sdmmc_host.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"

static const char *TAG = "sd_test";

/* ==================== 可调参数 ==================== */
#define MOUNT_POINT                 "/sdcard"
#define SD_BUS_WIDTH                4           /* 4 位；只有 CLK/CMD/D0 接线时改成 1 */
#define SD_FREQ_HS_KHZ              40000       /* 高速档 40MHz，失败会退回 20MHz */
#define SD_FORMAT_IF_MOUNT_FAILED   0           /* 1 = 挂载失败时自动格式化(清空卡) */
#define TEST_FILE_SIZE              (4 * 1024 * 1024)   /* 顺序读写测试文件大小 */
#define TEST_CHUNK_SIZE             (32 * 1024)         /* 每次 fwrite/fread 的块大小 */
#define SMALL_FILE_COUNT            20
#define SMALL_FILE_SIZE             (16 * 1024)

/* 文件内容显示（挂载后把根目录里的文件内容打印到串口） */
#define SD_DUMP_FILE_CONTENT        1           /* 1 = 显示，0 = 只列文件名 */
#define SD_DUMP_MAX_FILES           6           /* 最多显示几个文件，防止刷屏 */
#define SD_DUMP_MAX_BYTES           512         /* 单个文件最多读多少字节 */
/* ================================================= */

#define TEST_FILE       MOUNT_POINT "/sdtest.bin"
#define SMALL_FILE_DIR  MOUNT_POINT "/small"

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

/* 可复现的测试图样：同一个偏移永远得到同一个字节，读回时才能校验 */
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

static bool verify_pattern(const uint8_t *buf, size_t len, size_t base)
{
    for (size_t i = 0; i < len; i++) {
        if (buf[i] != pattern_byte(base + i)) {
            ESP_LOGE(TAG, "校验失败: 偏移 %u 期望 0x%02X 实际 0x%02X",
                     (unsigned)(base + i), pattern_byte(base + i), buf[i]);
            return false;
        }
    }
    return true;
}

/* FATFS 的 VFS 层不实现 statvfs（会返回 ENOSYS/88），必须用 IDF 自己的 esp_vfs_fat_info */
static void print_fs_info(void)
{
    uint64_t total = 0;
    uint64_t freeb = 0;
    const esp_err_t err = esp_vfs_fat_info(MOUNT_POINT, &total, &freeb);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "读取分区信息失败: %s", esp_err_to_name(err));
        return;
    }

    ESP_LOGI(TAG, "分区容量: 总 %llu MB, 可用 %llu MB, 已用 %llu MB",
             (unsigned long long)(total / (1024 * 1024)),
             (unsigned long long)(freeb / (1024 * 1024)),
             (unsigned long long)((total - freeb) / (1024 * 1024)));
}

/* 列一遍根目录，顺便验证目录读功能 */
static void list_root(void)
{
    DIR *dir = opendir(MOUNT_POINT);
    if (dir == NULL) {
        ESP_LOGW(TAG, "打开目录失败: errno=%d", errno);
        return;
    }

    ESP_LOGI(TAG, "根目录内容:");
    struct dirent *ent;
    int count = 0;
    while ((ent = readdir(dir)) != NULL) {
        if (ent->d_name[0] == '.') {
            continue;
        }
        char path[320];     /* 长文件名最长 255，加挂载点前缀要留够 */
        snprintf(path, sizeof(path), "%s/%s", MOUNT_POINT, ent->d_name);

        struct stat st;
        if (stat(path, &st) == 0) {
            ESP_LOGI(TAG, "  %-24s %8ld 字节", ent->d_name, (long)st.st_size);
        }
        count++;
    }
    closedir(dir);
    ESP_LOGI(TAG, "共 %d 个条目", count);
}

/* 判断是否像文本：没有 NUL，且没有除 \r \n \t 之外的控制字符 */
static bool looks_like_text(const uint8_t *buf, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        const uint8_t c = buf[i];
        if (c == 0x00) {
            return false;
        }
        if (c < 0x20 && c != '\r' && c != '\n' && c != '\t') {
            return false;
        }
    }
    return true;
}

/* 文本按行打印，超长行自动折成 96 字符一段（ESP_LOG 单行缓冲有限） */
static void dump_text(const uint8_t *buf, size_t len, bool truncated, long total)
{
    char line[100];
    size_t n = 0;

    for (size_t i = 0; i < len; i++) {
        char c = (char)buf[i];
        if (c == '\r') {
            continue;
        }
        if (c == '\n') {
            if (n > 0) {
                line[n] = '\0';
                ESP_LOGI(TAG, "  | %s", line);
                n = 0;
            }
            continue;
        }
        line[n++] = (c == '\t') ? ' ' : c;
        if (n >= sizeof(line) - 1) {
            line[n] = '\0';
            ESP_LOGI(TAG, "  | %s", line);
            n = 0;
        }
    }
    if (n > 0) {
        line[n] = '\0';
        ESP_LOGI(TAG, "  | %s", line);
    }
    if (truncated) {
        ESP_LOGI(TAG, "  | ... (文件共 %ld 字节，只显示前 %u 字节)", total, (unsigned)len);
    }
}

/* 二进制按 16 字节一行做十六进制 + ASCII 显示 */
static void dump_hex(const uint8_t *buf, size_t len, bool truncated, long total)
{
    char hex[16 * 3 + 4];
    char txt[17];

    for (size_t off = 0; off < len; off += 16) {
        size_t p = 0;
        for (size_t i = 0; i < 16; i++) {
            if (off + i < len) {
                const uint8_t b = buf[off + i];
                p += (size_t)snprintf(hex + p, sizeof(hex) - p, "%02X ", b);
                txt[i] = (b >= 0x20 && b < 0x7F) ? (char)b : '.';
            } else {
                p += (size_t)snprintf(hex + p, sizeof(hex) - p, "   ");
                txt[i] = ' ';
            }
        }
        txt[16] = '\0';
        ESP_LOGI(TAG, "  %04X: %s|%s|", (unsigned)off, hex, txt);
    }
    if (truncated) {
        ESP_LOGI(TAG, "  ... (文件共 %ld 字节，只显示前 %u 字节)", total, (unsigned)len);
    }
}

/* 跳过本测试自己生成的文件，避免把自己的测试数据当用户文件打印 */
static bool is_own_artifact(const char *name)
{
    return (strncmp(name, "sdtest", 6) == 0) || (strcmp(name, "small") == 0);
}

/* 把根目录里每个普通文件的内容打印出来（目录、空文件跳过） */
static void show_root_file_contents(void)
{
    DIR *dir = opendir(MOUNT_POINT);
    if (dir == NULL) {
        ESP_LOGW(TAG, "打开目录失败: errno=%d", errno);
        return;
    }

    uint8_t *buf = malloc(SD_DUMP_MAX_BYTES);
    if (buf == NULL) {
        closedir(dir);
        return;
    }

    ESP_LOGI(TAG, "----- SD 卡文件内容 -----");
    struct dirent *ent;
    int shown = 0;
    int total_files = 0;

    while ((ent = readdir(dir)) != NULL) {
        if (ent->d_name[0] == '.' || is_own_artifact(ent->d_name)) {
            continue;
        }

        char path[320];
        snprintf(path, sizeof(path), "%s/%s", MOUNT_POINT, ent->d_name);

        struct stat st;
        if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) {
            continue;       /* 目录、符号链接之类不展开 */
        }
        total_files++;

        if (st.st_size == 0) {
            ESP_LOGI(TAG, "[%s] 空文件，跳过", ent->d_name);
            continue;
        }
        if (shown >= SD_DUMP_MAX_FILES) {
            continue;       /* 先统计总数，最后统一提示被截断 */
        }

        FILE *f = fopen(path, "rb");
        if (f == NULL) {
            ESP_LOGW(TAG, "[%s] 打开失败: errno=%d", ent->d_name, errno);
            continue;
        }
        const size_t r = fread(buf, 1, SD_DUMP_MAX_BYTES, f);
        fclose(f);

        const bool truncated = (size_t)st.st_size > r;
        ESP_LOGI(TAG, "[%s] %ld 字节", ent->d_name, (long)st.st_size);
        if (looks_like_text(buf, r)) {
            dump_text(buf, r, truncated, (long)st.st_size);
        } else {
            ESP_LOGI(TAG, "  (二进制文件，按十六进制显示)");
            dump_hex(buf, r, truncated, (long)st.st_size);
        }
        shown++;
    }

    closedir(dir);
    free(buf);

    if (total_files == 0) {
        ESP_LOGI(TAG, "卡上没有可显示的文件");
    } else if (total_files > shown) {
        ESP_LOGI(TAG, "共 %d 个文件，只显示了前 %d 个（改 SD_DUMP_MAX_FILES 可放开）",
                 total_files, shown);
    }
}

/* 顺序写：返回 KB/s，失败返回 -1 */
static int test_seq_write(const char *path, size_t total)
{
    FILE *f = fopen(path, "wb");
    if (f == NULL) {
        ESP_LOGE(TAG, "打开文件写失败: %s (errno=%d)", path, errno);
        return -1;
    }

    uint8_t *buf = malloc(TEST_CHUNK_SIZE);
    if (buf == NULL) {
        fclose(f);
        return -1;
    }

    size_t done = 0;
    const int64_t t0 = now_ms();
    while (done < total) {
        size_t n = total - done;
        if (n > TEST_CHUNK_SIZE) {
            n = TEST_CHUNK_SIZE;
        }
        fill_pattern(buf, n, done);

        if (fwrite(buf, 1, n, f) != n) {
            ESP_LOGE(TAG, "fwrite 失败: 已写 %u 字节 (errno=%d)", (unsigned)done, errno);
            free(buf);
            fclose(f);
            return -1;
        }
        done += n;
    }
    fflush(f);
    fsync(fileno(f));       /* 把 FAT 表和缓存真正刷到卡上，测出的才是真实速度 */
    fclose(f);
    free(buf);

    const int64_t dt = now_ms() - t0;
    const int kbps = (int)(((uint64_t)total / 1024) * 1000ull / (uint64_t)(dt > 0 ? dt : 1));
    ESP_LOGI(TAG, "顺序写 %u KB 用时 %lld ms -> %d KB/s", (unsigned)(total / 1024),
             (long long)dt, kbps);
    return kbps;
}

/* 顺序读 + 逐字节校验：返回 KB/s，失败返回 -1 */
static int test_seq_read(const char *path, size_t total)
{
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        ESP_LOGE(TAG, "打开文件读失败: %s (errno=%d)", path, errno);
        return -1;
    }

    uint8_t *buf = malloc(TEST_CHUNK_SIZE);
    if (buf == NULL) {
        fclose(f);
        return -1;
    }

    size_t done = 0;
    bool ok = true;
    const int64_t t0 = now_ms();
    while (done < total) {
        size_t n = total - done;
        if (n > TEST_CHUNK_SIZE) {
            n = TEST_CHUNK_SIZE;
        }

        const size_t r = fread(buf, 1, n, f);
        if (r != n) {
            ESP_LOGE(TAG, "fread 短读: 期望 %u 实际 %u (errno=%d)", (unsigned)n, (unsigned)r, errno);
            ok = false;
            break;
        }
        if (!verify_pattern(buf, n, done)) {
            ok = false;
            break;
        }
        done += n;
    }
    fclose(f);
    free(buf);

    if (!ok) {
        return -1;
    }

    const int64_t dt = now_ms() - t0;
    const int kbps = (int)(((uint64_t)total / 1024) * 1000ull / (uint64_t)(dt > 0 ? dt : 1));
    ESP_LOGI(TAG, "顺序读 %u KB 用时 %lld ms -> %d KB/s，数据校验通过", (unsigned)(total / 1024),
             (long long)dt, kbps);
    return kbps;
}

/* 小文件写测试：测的是 FAT 元数据与簇分配开销，数值通常远低于顺序写 */
static int test_small_files(void)
{
    if (mkdir(SMALL_FILE_DIR, 0777) != 0 && errno != EEXIST) {
        ESP_LOGW(TAG, "创建目录失败: errno=%d", errno);
    }

    uint8_t *buf = malloc(SMALL_FILE_SIZE);
    if (buf == NULL) {
        return -1;
    }

    char path[96];
    const int64_t t0 = now_ms();
    for (int i = 0; i < SMALL_FILE_COUNT; i++) {
        snprintf(path, sizeof(path), SMALL_FILE_DIR "/f%02d.bin", i);
        FILE *f = fopen(path, "wb");
        if (f == NULL) {
            ESP_LOGE(TAG, "创建小文件失败: %s (errno=%d)", path, errno);
            free(buf);
            return -1;
        }
        fill_pattern(buf, SMALL_FILE_SIZE, (size_t)i * SMALL_FILE_SIZE);
        fwrite(buf, 1, SMALL_FILE_SIZE, f);
        fflush(f);
        fsync(fileno(f));
        fclose(f);
    }
    const int64_t dt = now_ms() - t0;
    free(buf);

    const size_t total = (size_t)SMALL_FILE_COUNT * SMALL_FILE_SIZE;
    const int kbps = (int)(((uint64_t)total / 1024) * 1000ull / (uint64_t)(dt > 0 ? dt : 1));
    ESP_LOGI(TAG, "小文件写 %d 个 × %u KB 用时 %lld ms -> %d KB/s",
             SMALL_FILE_COUNT, (unsigned)(SMALL_FILE_SIZE / 1024), (long long)dt, kbps);
    return kbps;
}

/* 挂载：先试 40MHz，失败再退回 20MHz（部分卡/长线在 HS 下不稳） */
static esp_err_t mount_card(sdmmc_card_t **out_card)
{
    esp_vfs_fat_sdmmc_mount_config_t mount_cfg = {
        .format_if_mount_failed = (SD_FORMAT_IF_MOUNT_FAILED != 0),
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
        /* 内部上拉只够调试，正式板子要外接 10k */
        slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;

        ESP_LOGI(TAG, "尝试挂载: %d MHz, %d 位总线", freqs[attempt] / 1000, SD_BUS_WIDTH);
        last_err = esp_vfs_fat_sdmmc_mount(MOUNT_POINT, &host, &slot, &mount_cfg, out_card);
        if (last_err == ESP_OK) {
            return ESP_OK;
        }

        ESP_LOGW(TAG, "%d MHz 挂载失败: %s", freqs[attempt] / 1000, esp_err_to_name(last_err));
        *out_card = NULL;
        sdmmc_host_deinit();   /* 换频率重试前必须反初始化，否则会 INVALID_STATE */
    }

    return last_err;
}

void app_main(void)
{
    ESP_LOGI(TAG, "===== ESP32-S31 SD 卡测试开始 =====");
    ESP_LOGI(TAG, "引脚: CLK=IO%d CMD=IO%d D0=IO%d D1=IO%d D2=IO%d D3=IO%d",
             24, 25, 20, 21, 22, 23);
    ESP_LOGI(TAG, "需要外部 10k 上拉: CMD / D0~D3；卡必须是 FAT32（exFAT 不支持）");

    sdmmc_card_t *card = NULL;
    esp_err_t ret = mount_card(&card);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "挂载失败: %s", esp_err_to_name(ret));
        if (ret == ESP_FAIL) {
            ESP_LOGE(TAG, "文件系统无法识别。请把卡格式化为 FAT32，"
                          "或把 SD_FORMAT_IF_MOUNT_FAILED 改为 1 让程序自动格式化（会清空卡）");
        } else {
            ESP_LOGE(TAG, "硬件层错误。逐项检查: 3.3V 供电、CMD/D0~D3 的 10k 上拉、"
                          "引脚是否与上面一致、卡座是否接触良好");
        }
        return;
    }

    ESP_LOGI(TAG, "挂载成功，挂载点 %s", MOUNT_POINT);
    sdmmc_card_print_info(stdout, card);
    print_fs_info();
    list_root();

#if SD_DUMP_FILE_CONTENT
    /* 把卡里已有文件的内容读出来打印：文本按行，二进制按十六进制 */
    show_root_file_contents();
#endif

    /* ---- 顺序读写测试 ---- */
    ESP_LOGI(TAG, "----- 顺序读写测试 (%u KB) -----", (unsigned)(TEST_FILE_SIZE / 1024));
    const int wr = test_seq_write(TEST_FILE, TEST_FILE_SIZE);
    const int rd = test_seq_read(TEST_FILE, TEST_FILE_SIZE);

    /* ---- 小文件测试 ---- */
    ESP_LOGI(TAG, "----- 小文件测试 -----");
    const int small = test_small_files();

    /* ---- 汇总 ---- */
    ESP_LOGI(TAG, "===== 结果汇总 =====");
    ESP_LOGI(TAG, "顺序写   : %d KB/s", wr);
    ESP_LOGI(TAG, "顺序读   : %d KB/s", rd);
    ESP_LOGI(TAG, "小文件写 : %d KB/s", small);
    ESP_LOGI(TAG, "总线     : %d 位%s @ %d kHz",
             (int)(1u << card->log_bus_width),
             card->is_ddr ? " DDR" : "",
             card->real_freq_khz);

    /* ---- 清理测试文件，不给你留垃圾 ---- */
    unlink(TEST_FILE);
    char path[96];
    for (int i = 0; i < SMALL_FILE_COUNT; i++) {
        snprintf(path, sizeof(path), SMALL_FILE_DIR "/f%02d.bin", i);
        unlink(path);
    }
    rmdir(SMALL_FILE_DIR);
    ESP_LOGI(TAG, "测试文件已清理");

    print_fs_info();

    ESP_ERROR_CHECK(esp_vfs_fat_sdcard_unmount(MOUNT_POINT, card));
    ESP_LOGI(TAG, "已卸载，测试结束。重新跑一次请按 RST");
}
