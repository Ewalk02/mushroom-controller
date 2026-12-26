#include "storage.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "esp_timer.h"

#include "board_config.h"
#include "light_cal.h"
#include "bsp/esp32_p4_platform.h"
#include "driver/sdmmc_host.h"
#include "esp_crc.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "sd_pwr_ctrl_by_on_chip_ldo.h"
#include "sdmmc_cmd.h"

static const char *TAG = "storage";
static bool s_nvs_ready;
static bool s_sd_mounted;

static bool mkdir_if_needed(const char *path)
{
    struct stat st;
    if (stat(path, &st) == 0) {
        return S_ISDIR(st.st_mode);
    }
    return mkdir(path, 0775) == 0;
}

esp_err_t storage_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_LOGW(TAG, "NVS needs erase before use");
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    s_nvs_ready = err == ESP_OK;
    if (!s_nvs_ready) {
        ESP_LOGE(TAG, "NVS init failed: %s", esp_err_to_name(err));
    }
    return err;
}

bool storage_sd_mounted(void)
{
    return s_sd_mounted;
}

int storage_sd_free_mb(void)
{
    static int s_cached_mb = -1;
    static int64_t s_cached_us;

    if (!s_sd_mounted) {
        s_cached_mb = -1;
        return -1;
    }

    const int64_t now = esp_timer_get_time();
    if (s_cached_mb >= 0 && (now - s_cached_us) < 5000000) {
        return s_cached_mb;
    }

    uint64_t total_bytes = 0;
    uint64_t free_bytes = 0;
    if (esp_vfs_fat_info(BSP_SD_MOUNT_POINT, &total_bytes, &free_bytes) != ESP_OK) {
        ESP_LOGW(TAG, "microSD free-space query failed");
        return s_cached_mb;
    }

    s_cached_mb = (int)(free_bytes / (1024ULL * 1024ULL));
    s_cached_us = now;
    ESP_LOGI(TAG, "microSD %llu MB total, %d MB free",
             (unsigned long long)(total_bytes / (1024ULL * 1024ULL)), s_cached_mb);
    return s_cached_mb;
}

/* ESP-Hosted already owns the SDMMC controller for the C6 on slot 1.
 * The card on slot 0 shares that controller, so host init/deinit must be skipped. */
static esp_err_t sd_host_init_dummy(void)
{
    return ESP_OK;
}

static esp_err_t sd_host_deinit_dummy(int slot)
{
    (void)slot;
    return ESP_OK;
}

esp_err_t storage_mount_sd(void)
{
    if (s_sd_mounted) {
        return ESP_OK;
    }

    const esp_vfs_fat_sdmmc_mount_config_t mount_config = {
        .format_if_mount_failed = false,
        .max_files = 16,
        .allocation_unit_size = 64 * 1024,
    };

    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.slot = SDMMC_HOST_SLOT_0;
    host.max_freq_khz = SDMMC_FREQ_HIGHSPEED;
    host.init = &sd_host_init_dummy;
    host.deinit_p = &sd_host_deinit_dummy;

    sd_pwr_ctrl_ldo_config_t ldo_config = {
        .ldo_chan_id = 4,
    };
    sd_pwr_ctrl_handle_t pwr_ctrl_handle = NULL;
    esp_err_t err = sd_pwr_ctrl_new_on_chip_ldo(&ldo_config, &pwr_ctrl_handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "microSD LDO init failed: %s", esp_err_to_name(err));
        return err;
    }
    host.pwr_ctrl_handle = pwr_ctrl_handle;

    const sdmmc_slot_config_t slot_config = {
        .cd = SDMMC_SLOT_NO_CD,
        .wp = SDMMC_SLOT_NO_WP,
        .width = 4,
        .flags = 0,
    };

    err = esp_vfs_fat_sdmmc_mount(BSP_SD_MOUNT_POINT, &host, &slot_config, &mount_config, &bsp_sdcard);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "microSD not mounted: %s. Control continues without card writes.",
                 esp_err_to_name(err));
        s_sd_mounted = false;
        return err;
    }
    s_sd_mounted = true;
    ESP_LOGI(TAG, "microSD mounted at %s", BSP_SD_MOUNT_POINT);
    storage_ensure_layout();
    (void)storage_sd_free_mb();
    return ESP_OK;
}

bool storage_ensure_layout(void)
{
    if (!s_sd_mounted) {
        return false;
    }
    const char *dirs[] = {
        "/sdcard/myco",
        "/sdcard/myco/config",
        "/sdcard/myco/profiles",
        "/sdcard/myco/grows",
        "/sdcard/myco/logs",
        "/sdcard/myco/logs/environment",
        "/sdcard/myco/logs/sessions",
        "/sdcard/myco/logs/equipment",
        "/sdcard/myco/logs/faults",
        "/sdcard/myco/logs/crashes",
        "/sdcard/myco/backups",
        "/sdcard/myco/backups/profiles",
        "/sdcard/myco/exports",
        "/sdcard/myco/assets",
        "/sdcard/myco/update",
    };
    bool ok = true;
    for (size_t i = 0; i < sizeof(dirs) / sizeof(dirs[0]); i++) {
        if (!mkdir_if_needed(dirs[i])) {
            ESP_LOGW(TAG, "Could not create %s", dirs[i]);
            ok = false;
        }
    }
    return ok;
}

static bool nvs_open_rw(nvs_handle_t *handle)
{
    if (!s_nvs_ready) {
        return false;
    }
    return nvs_open(STORAGE_NVS_NS, NVS_READWRITE, handle) == ESP_OK;
}

bool storage_nvs_get_str(const char *key, char *out, size_t out_len)
{
    if (out == NULL || out_len == 0) {
        return false;
    }
    out[0] = '\0';
    nvs_handle_t handle;
    if (!nvs_open_rw(&handle)) {
        return false;
    }
    size_t len = out_len;
    const esp_err_t err = nvs_get_str(handle, key, out, &len);
    nvs_close(handle);
    return err == ESP_OK;
}

bool storage_nvs_set_str(const char *key, const char *value)
{
    nvs_handle_t handle;
    if (!nvs_open_rw(&handle)) {
        return false;
    }
    esp_err_t err = nvs_set_str(handle, key, value ? value : "");
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "NVS write %s failed: %s", key, esp_err_to_name(err));
        return false;
    }
    char verify[1024];
    if (!storage_nvs_get_str(key, verify, sizeof(verify)) || strcmp(verify, value ? value : "") != 0) {
        ESP_LOGE(TAG, "NVS verify %s failed", key);
        return false;
    }
    return true;
}

bool storage_nvs_erase_key(const char *key)
{
    nvs_handle_t handle;
    if (key == NULL || !nvs_open_rw(&handle)) {
        return false;
    }
    const esp_err_t err = nvs_erase_key(handle, key);
    if (err == ESP_OK || err == ESP_ERR_NVS_NOT_FOUND) {
        nvs_commit(handle);
        nvs_close(handle);
        return true;
    }
    nvs_close(handle);
    return false;
}

bool storage_nvs_get_i32(const char *key, int32_t *out)
{
    nvs_handle_t handle;
    if (out == NULL || !nvs_open_rw(&handle)) {
        return false;
    }
    const esp_err_t err = nvs_get_i32(handle, key, out);
    nvs_close(handle);
    return err == ESP_OK;
}

bool storage_nvs_set_i32(const char *key, int32_t value)
{
    nvs_handle_t handle;
    if (!nvs_open_rw(&handle)) {
        return false;
    }
    esp_err_t err = nvs_set_i32(handle, key, value);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    if (err != ESP_OK) {
        return false;
    }
    int32_t verify = 0;
    return storage_nvs_get_i32(key, &verify) && verify == value;
}

bool storage_nvs_erase_user(void)
{
    nvs_handle_t handle;
    if (!nvs_open_rw(&handle)) {
        return false;
    }
    /* Calibration keys are intentionally left in place. */
    const char *keys[] = {
        "wifi_ssid", "wifi_pass", "tz", "setup_done", "grow_json",
        "settings_json", "clock_meta", "api_token",
        "ts_enable", "ts_channel", "ts_write_key",
        "ntfy_enable", "ntfy_topic", "ntfy_token", "ntfy_crash",
        "ntfy_repeat", "ntfy_mister", "ntfy_dew", "ntfy_humid",
        "ntfy_pause", "ntfy_fault", "ntfy_cr_en",
    };
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
        nvs_erase_key(handle, keys[i]);
    }
    const esp_err_t err = nvs_commit(handle);
    nvs_close(handle);
    return err == ESP_OK;
}

static uint32_t crc_text(const char *text)
{
    return esp_crc32_le(0, (const uint8_t *)text, strlen(text));
}

bool storage_write_atomic(const char *path, const char *text)
{
    if (!s_sd_mounted || path == NULL || text == NULL) {
        return false;
    }

    char tmp[160];
    char bak[160];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    snprintf(bak, sizeof(bak), "%s.bak", path);

    FILE *f = fopen(tmp, "w");
    if (f == NULL) {
        ESP_LOGE(TAG, "Could not open %s", tmp);
        return false;
    }
    const uint32_t crc = crc_text(text);
    const int wrote = fprintf(f, "MYCO1 %08lx\n%s", (unsigned long)crc, text);
    fflush(f);
    fsync(fileno(f));
    fclose(f);
    if (wrote < 0) {
        unlink(tmp);
        return false;
    }

    char check[2048];
    if (!storage_read_text(tmp, check, sizeof(check)) || strcmp(check, text) != 0) {
        ESP_LOGE(TAG, "Atomic write verify failed for %s", path);
        unlink(tmp);
        return false;
    }

    unlink(bak);
    rename(path, bak);
    if (rename(tmp, path) != 0) {
        ESP_LOGE(TAG, "Could not replace %s", path);
        rename(bak, path);
        return false;
    }
    return true;
}

bool storage_read_text(const char *path, char *out, size_t out_len)
{
    if (path == NULL || out == NULL || out_len == 0) {
        return false;
    }
    out[0] = '\0';
    FILE *f = fopen(path, "r");
    if (f == NULL) {
        return false;
    }
    char header[32] = {0};
    if (fgets(header, sizeof(header), f) == NULL) {
        fclose(f);
        return false;
    }
    unsigned long stored_crc = 0;
    const bool wrapped = sscanf(header, "MYCO1 %lx", &stored_crc) == 1;
    size_t used = 0;
    if (!wrapped) {
        used = strlen(header);
        if (used >= out_len) {
            fclose(f);
            return false;
        }
        memcpy(out, header, used + 1);
    }
    const size_t n = fread(out + used, 1, out_len - used - 1, f);
    used += n;
    out[used] = '\0';
    fclose(f);
    if (wrapped && crc_text(out) != stored_crc) {
        ESP_LOGW(TAG, "CRC mismatch in %s", path);
        return false;
    }
    return true;
}

bool storage_backup_calibration(void)
{
    const int full_scale = light_cal_full_scale();
    char body[320];
    snprintf(body, sizeof(body),
             "gpio=%d\nadc_bits=12\natten_db=12\nsamples=8\nraw_max=4095\n"
             "full_scale_raw=%d\nunits=relative_percent\nnot_lux=1\n",
             (int)BOARD_GPIO_LIGHT, full_scale);

    int32_t stored = 0;
    if (!storage_nvs_get_i32("light_fs", &stored) || stored != full_scale) {
        if (!storage_nvs_set_i32("light_fs", full_scale)) {
            ESP_LOGW(TAG, "Could not persist photoresistor full-scale count");
        }
    }

    if (!s_sd_mounted) {
        return true;
    }
    const bool a = storage_write_atomic("/sdcard/myco/config/calibration.json", body);
    const bool b = storage_write_atomic("/sdcard/myco/backups/calibration_backup.json", body);
    return a && b;
}

bool storage_append_line(const char *path, const char *line)
{
    if (!s_sd_mounted || path == NULL || line == NULL) {
        return false;
    }
    FILE *f = fopen(path, "a");
    if (f == NULL) {
        return false;
    }
    fputs(line, f);
    fputc('\n', f);
    fflush(f);
    fclose(f);
    return true;
}
