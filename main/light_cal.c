#include "light_cal.h"

#include "board_config.h"
#include "esp_log.h"
#include "storage.h"

static const char *TAG = "light_cal";
static bool s_ready;

void light_cal_init(void)
{
    s_ready = true;
    ESP_LOGI(TAG,
             "Photoresistor calibration preserved: GPIO%d, 12-bit, 12 dB, 8-sample average, "
             "full scale %d, percent = raw * 100 / %d, relative not lux",
             (int)BOARD_GPIO_LIGHT, BOARD_LIGHT_ADC_FULL_SCALE, BOARD_LIGHT_ADC_FULL_SCALE);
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
        .full_scale_raw = BOARD_LIGHT_ADC_FULL_SCALE,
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
    int percent = (raw * 100) / BOARD_LIGHT_ADC_FULL_SCALE;
    if (percent > 100) {
        percent = 100;
    }
    return percent;
}

bool light_cal_backup(void)
{
    if (!s_ready) {
        return false;
    }
    return storage_backup_calibration();
}
