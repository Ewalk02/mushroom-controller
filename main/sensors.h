#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool sht_present;
    bool sht_valid;
    float temperature_c;
    float humidity_rh;

    bool ina_present;
    bool ina_valid;
    float bus_voltage_v;
    float current_ma;
    float power_mw;

    bool light_present;
    int light_raw;
    int light_percent;

    uint8_t scan_addrs[16];
    int scan_count;
} sensor_reading_t;

void sensors_check_bus(void);
void sensors_try_sht3x(void);
void sensors_talk_i2c(void);
void sensors_init(void);
void sensors_poll(void);
void sensors_get(sensor_reading_t *out);
bool sensors_ina_present(void);

static inline float sensors_c_to_f(float temp_c)
{
    return (temp_c * 9.0f / 5.0f) + 32.0f;
}
