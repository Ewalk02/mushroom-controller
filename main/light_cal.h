#pragma once

#include <stdbool.h>
#include <stdint.h>

/*
 * Photoresistor calibration discovered in the existing firmware.
 *
 * Storage: compiled into main/board_config.h as BOARD_LIGHT_ADC_FULL_SCALE.
 * There is no dark-reference, bright-reference pair, lookup table, or NVS copy
 * in the hardware-test firmware. The established full-scale count is 3358,
 * which is the ADC reading that previously displayed as 82% of the 12-bit span.
 *
 * Conversion, preserved exactly:
 *   average 8 ADC samples
 *   clamp raw to 0..4095
 *   percent = (raw * 100) / 3358
 *   clamp percent to 100
 * Units are relative brightness, not lux.
 */

typedef struct {
    int gpio;
    int adc_bits;
    int atten_db;
    int sample_count;
    int raw_min;
    int raw_max;
    int full_scale_raw;
    bool relative_not_lux;
} light_cal_info_t;

void light_cal_init(void);
light_cal_info_t light_cal_info(void);
int light_cal_clamp_raw(int raw);
int light_cal_raw_to_percent(int raw);
int light_cal_full_scale(void);
bool light_cal_set_full_scale(int raw);
bool light_cal_reset_default(void);
bool light_cal_backup(void);
