#include "touch_guard.h"

#include <string.h>

#include "bsp/esp32_p4_platform.h"
#include "driver/i2c_master.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"

static const char *TAG = "touch";

#define GT911_ADDR_PRIMARY      0x5D
#define GT911_ADDR_BACKUP       0x14
#define GT911_PRODUCT_ID        0x8140
#define GT911_CONFIG            0x8047
#define GT911_CHECKSUM          0x80FF
#define GT911_CONFIG_FRESH      0x8100
#define GT911_STATUS            0x814E
#define GT911_POINT1            0x814F
#define GT911_CONFIG_LEN        184

#define NATIVE_W                480
#define NATIVE_H                800
#define LANDSCAPE_W             800
#define LANDSCAPE_H             480

#define PRESS_SAMPLES           3
#define RELEASE_SAMPLES         2
#define MAX_JUMP_PX             90
#define CHATTER_WINDOW_US       1000000
#define CHATTER_PRESS_LIMIT     8
#define CHATTER_FREEZE_US       2000000
#define REJECT_LOG_PERIOD_US    1000000

static i2c_master_dev_handle_t s_dev;
static uint8_t s_addr;
static bool s_ready;

static bool s_pressed;
static int s_x;
static int s_y;
static int s_cand_x;
static int s_cand_y;
static int s_press_n;
static int s_release_n;
static int64_t s_freeze_until_us;
static int64_t s_chatter_window_us;
static int s_chatter_presses;
static int64_t s_last_reject_log_us;
static uint32_t s_rejected;
static uint32_t s_accepted;

static esp_err_t gt911_write(uint16_t reg, const uint8_t *data, size_t len)
{
    uint8_t buf[2 + GT911_CONFIG_LEN + 1];
    if (len > GT911_CONFIG_LEN + 1) {
        return ESP_ERR_INVALID_SIZE;
    }
    buf[0] = (uint8_t)(reg >> 8);
    buf[1] = (uint8_t)(reg & 0xFF);
    if (len > 0 && data != NULL) {
        memcpy(&buf[2], data, len);
    }
    return i2c_master_transmit(s_dev, buf, 2 + len, 50);
}

static esp_err_t gt911_read(uint16_t reg, uint8_t *data, size_t len)
{
    const uint8_t addr[2] = {(uint8_t)(reg >> 8), (uint8_t)(reg & 0xFF)};
    return i2c_master_transmit_receive(s_dev, addr, sizeof(addr), data, len, 50);
}

static uint8_t config_checksum(const uint8_t *cfg)
{
    uint8_t sum = 0;
    for (int i = 0; i < GT911_CONFIG_LEN; i++) {
        sum = (uint8_t)(sum + cfg[i]);
    }
    return (uint8_t)((~sum) + 1);
}

static void log_reject(const char *why, int x, int y, int strength)
{
    s_rejected++;
    const int64_t now = esp_timer_get_time();
    if (s_last_reject_log_us != 0 && (now - s_last_reject_log_us) < REJECT_LOG_PERIOD_US) {
        return;
    }
    s_last_reject_log_us = now;
    ESP_LOGW(TAG, "Rejected %s sample x=%d y=%d size=%d (rejected %lu, accepted %lu)",
             why, x, y, strength, (unsigned long)s_rejected, (unsigned long)s_accepted);
}

static bool add_gt911(i2c_master_bus_handle_t bus, uint8_t addr)
{
    const i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = 100000,
    };
    if (i2c_master_bus_add_device(bus, &cfg, &s_dev) != ESP_OK) {
        s_dev = NULL;
        return false;
    }
    s_addr = addr;
    uint8_t id[4] = {0};
    if (gt911_read(GT911_PRODUCT_ID, id, sizeof(id)) != ESP_OK) {
        i2c_master_bus_rm_device(s_dev);
        s_dev = NULL;
        return false;
    }
    ESP_LOGI(TAG, "GT911 at 0x%02X id %c%c%c%c, 100 kHz",
             addr, id[0], id[1], id[2], id[3] ? id[3] : ' ');
    return true;
}

static void tune_config(void)
{
    uint8_t cfg[GT911_CONFIG_LEN];
    uint8_t checksum = 0;
    if (gt911_read(GT911_CONFIG, cfg, sizeof(cfg)) != ESP_OK ||
        gt911_read(GT911_CHECKSUM, &checksum, 1) != ESP_OK) {
        ESP_LOGW(TAG, "Could not read GT911 config");
        return;
    }

    ESP_LOGI(TAG,
             "GT911 config ver=%u touch=%u leave=%u noise=%u shake=0x%02X switch1=0x%02X checksum=0x%02X",
             cfg[0], cfg[0x8053 - GT911_CONFIG], cfg[0x8054 - GT911_CONFIG],
             cfg[0x8052 - GT911_CONFIG], cfg[0x804F - GT911_CONFIG],
             cfg[0x804D - GT911_CONFIG], checksum);

    bool changed = false;
    if ((cfg[0x804D - GT911_CONFIG] & 0x04) == 0) {
        cfg[0x804D - GT911_CONFIG] |= 0x04; /* Software noise reduction. */
        changed = true;
    }
    if (cfg[0x804F - GT911_CONFIG] < 0x33) {
        cfg[0x804F - GT911_CONFIG] = 0x33; /* Press/release debounce. */
        changed = true;
    }
    if ((cfg[0x8052 - GT911_CONFIG] & 0x0F) < 0x0F) {
        cfg[0x8052 - GT911_CONFIG] = (uint8_t)((cfg[0x8052 - GT911_CONFIG] & 0xF0) | 0x0F);
        changed = true;
    }
    if (cfg[0x8053 - GT911_CONFIG] < 0x70) {
        cfg[0x8053 - GT911_CONFIG] = 0x70;
        changed = true;
    }
    const uint8_t leave = (uint8_t)((cfg[0x8053 - GT911_CONFIG] * 3) / 5);
    if (cfg[0x8054 - GT911_CONFIG] != leave) {
        cfg[0x8054 - GT911_CONFIG] = leave;
        changed = true;
    }
    if (!changed) {
        ESP_LOGI(TAG, "GT911 config already uses the noise-resistant thresholds");
        return;
    }

    if (cfg[0] < 0xFE) {
        cfg[0] = (uint8_t)(cfg[0] + 1);
    }
    const uint8_t fresh_sum = config_checksum(cfg);
    uint8_t block[GT911_CONFIG_LEN + 1];
    memcpy(block, cfg, GT911_CONFIG_LEN);
    block[GT911_CONFIG_LEN] = fresh_sum;
    const uint8_t fresh = 1;
    if (gt911_write(GT911_CONFIG, block, sizeof(block)) != ESP_OK ||
        gt911_write(GT911_CONFIG_FRESH, &fresh, 1) != ESP_OK) {
        ESP_LOGW(TAG, "GT911 config write failed");
        return;
    }
    vTaskDelay(pdMS_TO_TICKS(20));

    uint8_t verify[GT911_CONFIG_LEN];
    if (gt911_read(GT911_CONFIG, verify, sizeof(verify)) == ESP_OK) {
        ESP_LOGI(TAG,
                 "GT911 config updated ver=%u touch=%u leave=%u noise=%u shake=0x%02X switch1=0x%02X",
                 verify[0], verify[0x8053 - GT911_CONFIG], verify[0x8054 - GT911_CONFIG],
                 verify[0x8052 - GT911_CONFIG], verify[0x804F - GT911_CONFIG],
                 verify[0x804D - GT911_CONFIG]);
    }
}

static void map_landscape(uint16_t raw_x, uint16_t raw_y, int *x, int *y)
{
    /* Match the working BSP flags: mirror Y on the native 480x800 panel, then swap. */
    uint16_t mx = raw_x;
    uint16_t my = (uint16_t)(NATIVE_H - raw_y);
    *x = my;
    *y = mx;
    if (*x >= LANDSCAPE_W) {
        *x = LANDSCAPE_W - 1;
    }
    if (*y >= LANDSCAPE_H) {
        *y = LANDSCAPE_H - 1;
    }
    if (*x < 0) {
        *x = 0;
    }
    if (*y < 0) {
        *y = 0;
    }
}

static bool near_point(int x0, int y0, int x1, int y1)
{
    const int dx = x0 - x1;
    const int dy = y0 - y1;
    return (dx * dx + dy * dy) <= (MAX_JUMP_PX * MAX_JUMP_PX);
}

static void note_press_start(void)
{
    const int64_t now = esp_timer_get_time();
    if (s_chatter_window_us == 0 || (now - s_chatter_window_us) > CHATTER_WINDOW_US) {
        s_chatter_window_us = now;
        s_chatter_presses = 0;
    }
    s_chatter_presses++;
    if (s_chatter_presses >= CHATTER_PRESS_LIMIT) {
        s_freeze_until_us = now + CHATTER_FREEZE_US;
        s_pressed = false;
        s_press_n = 0;
        s_release_n = 0;
        ESP_LOGW(TAG, "Touch frozen for 2 s after %d presses in 1 s", s_chatter_presses);
    }
}

static void handle_point(int x, int y)
{
    s_release_n = 0;
    if (s_pressed) {
        if (!near_point(s_x, s_y, x, y)) {
            log_reject("jump", x, y, 0);
            return;
        }
        s_x = x;
        s_y = y;
        return;
    }

    if (s_press_n == 0 || !near_point(s_cand_x, s_cand_y, x, y)) {
        s_cand_x = x;
        s_cand_y = y;
        s_press_n = 1;
        return;
    }
    s_cand_x = x;
    s_cand_y = y;
    s_press_n++;
    if (s_press_n >= PRESS_SAMPLES) {
        s_pressed = true;
        s_x = x;
        s_y = y;
        s_accepted++;
        note_press_start();
    }
}

static void handle_release_sample(void)
{
    s_press_n = 0;
    if (!s_pressed) {
        return;
    }
    s_release_n++;
    if (s_release_n >= RELEASE_SAMPLES) {
        s_pressed = false;
        s_release_n = 0;
    }
}

static void touch_read(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    data->point.x = s_x;
    data->point.y = s_y;
    data->state = s_pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;

    if (!s_ready || s_dev == NULL) {
        data->state = LV_INDEV_STATE_RELEASED;
        return;
    }

    const int64_t now = esp_timer_get_time();
    if (s_freeze_until_us > now) {
        s_pressed = false;
        data->state = LV_INDEV_STATE_RELEASED;
        return;
    }

    uint8_t status = 0;
    if (gt911_read(GT911_STATUS, &status, 1) != ESP_OK) {
        log_reject("i2c", s_x, s_y, 0);
        s_pressed = false;
        s_press_n = 0;
        s_release_n = 0;
        data->state = LV_INDEV_STATE_RELEASED;
        return;
    }

    /* Buffer not ready: keep the last filtered state and do not clear 0x814E. */
    if ((status & 0x80) == 0) {
        data->point.x = s_x;
        data->point.y = s_y;
        data->state = s_pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
        return;
    }

    const uint8_t count = (uint8_t)(status & 0x0F);
    const bool large = (status & 0x40) != 0;
    uint8_t clear = 0;
    if (count == 0 || count > 5 || large) {
        gt911_write(GT911_STATUS, &clear, 1);
        if (large) {
            log_reject("large", s_x, s_y, 0);
        }
        handle_release_sample();
        data->point.x = s_x;
        data->point.y = s_y;
        data->state = s_pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
        return;
    }

    uint8_t point[8] = {0};
    if (gt911_read(GT911_POINT1, point, sizeof(point)) != ESP_OK) {
        gt911_write(GT911_STATUS, &clear, 1);
        log_reject("i2c-point", s_x, s_y, 0);
        s_pressed = false;
        data->state = LV_INDEV_STATE_RELEASED;
        return;
    }
    gt911_write(GT911_STATUS, &clear, 1);

    const uint16_t raw_x = (uint16_t)(((uint16_t)point[2] << 8) | point[1]);
    const uint16_t raw_y = (uint16_t)(((uint16_t)point[4] << 8) | point[3]);
    const uint16_t strength = (uint16_t)(((uint16_t)point[6] << 8) | point[5]);
    if (raw_x >= NATIVE_W || raw_y >= NATIVE_H || strength == 0) {
        log_reject("range", raw_x, raw_y, strength);
        handle_release_sample();
        data->point.x = s_x;
        data->point.y = s_y;
        data->state = s_pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
        return;
    }

    int x = 0;
    int y = 0;
    map_landscape(raw_x, raw_y, &x, &y);
    handle_point(x, y);
    data->point.x = s_x;
    data->point.y = s_y;
    data->state = s_pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

bool touch_guard_start(void)
{
    i2c_master_bus_handle_t bus = bsp_i2c_get_handle();
    if (bus == NULL) {
        ESP_LOGW(TAG, "Touch guard skipped: I2C bus is missing");
        return false;
    }
    if (!add_gt911(bus, GT911_ADDR_PRIMARY) && !add_gt911(bus, GT911_ADDR_BACKUP)) {
        ESP_LOGW(TAG, "Touch guard skipped: GT911 did not answer");
        return false;
    }

    lv_indev_t *indev = bsp_display_get_input_dev();
    if (indev == NULL) {
        ESP_LOGW(TAG, "Touch guard skipped: LVGL input device is missing");
        return false;
    }

    if (bsp_display_lock(1000) != ESP_OK) {
        ESP_LOGW(TAG, "Touch guard skipped: display lock failed");
        return false;
    }
    tune_config();
    lv_indev_set_read_cb(indev, touch_read);
    s_ready = true;
    bsp_display_unlock();
    ESP_LOGI(TAG, "Touch guard active on 0x%02X", s_addr);
    return true;
}
