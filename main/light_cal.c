#include "light_cal.h"

#include "board_config.h"
#include "esp_log.h"
#include "storage.h"

static const char *TAG = "light_cal";
static bool s_ready;
static int s_full_scale = BOARD_LIGHT_ADC_FULL_SCALE;

static int clamp_full_scale(int raw)
{
    if (raw < 200) {
        return 200;
    }
    if (raw > 4095) {
        return 4095;
    }
    return raw;
}

void light_cal_init(void)
{
    int32_t stored = 0;
    if (storage_nvs_get_i32("light_fs", &stored) && stored >= 200 && stored <= 4095) {
        s_full_scale = (int)stored;
    } else {
        s_full_scale = BOARD_LIGHT_ADC_FULL_SCALE;
        storage_nvs_set_i32("light_fs", s_full_scale);
    }
    s_ready = true;
    ESP_LOGI(TAG,
             "Photoresistor calibration: GPIO%d, 12-bit, 12 dB, 8-sample average, "
             "full scale %d, percent = raw * 100 / %d, relative not lux",
             (int)BOARD_GPIO_LIGHT, s_full_scale, s_full_scale);
}

light_cal_info_t light_cal_info(void)
{
    const light_cal_info_t info = {
        .gpio = (int)BOARD_GPIO_LIGHT,
        .adc_bits = 12,
        .atten_db = 12,
        .sample_count = 8,
        .raw_min = 0,
        .raw_max = 4095,
        .full_scale_raw = s_full_scale,
        .relative_not_lux = true,
    };
    return info;
}

int light_cal_clamp_raw(int raw)
{
    if (raw < 0) {
        return 0;
    }
    if (raw > 4095) {
        return 4095;
    }
    return raw;
}

int light_cal_raw_to_percent(int raw)
{
    raw = light_cal_clamp_raw(raw);
    int percent = (raw * 100) / s_full_scale;
    if (percent > 100) {
        percent = 100;
    }
    return percent;
}

int light_cal_full_scale(void)
{
    return s_full_scale;
}

bool light_cal_set_full_scale(int raw)
{
    s_full_scale = clamp_full_scale(raw);
    if (!storage_nvs_set_i32("light_fs", s_full_scale)) {
        return false;
    }
    ESP_LOGI(TAG, "Photoresistor 100%% full scale set to %d", s_full_scale);
    return light_cal_backup();
}

bool light_cal_reset_default(void)
{
    return light_cal_set_full_scale(BOARD_LIGHT_ADC_FULL_SCALE);
}

bool light_cal_backup(void)
{
    if (!s_ready) {
        return false;
    }
    return storage_backup_calibration();
}
