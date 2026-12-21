#include "logger.h"

#include <stdio.h>
#include <time.h>

#include "control.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "grow.h"
#include "outputs.h"
#include "sensors.h"
#include "storage.h"
#include "time_mgr.h"

static const char *TAG = "logger";

static void logger_task(void *arg)
{
    (void)arg;
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(60000));
        if (!storage_sd_mounted()) {
            continue;
        }
        sensor_reading_t sensors;
        output_status_t outputs;
        sensors_get(&sensors);
        outputs_get_status(&outputs);
        const grow_session_t grow = grow_get();
        char stamp[32];
        time_mgr_format(stamp, sizeof(stamp));
        char line[320];
        snprintf(line, sizeof(line),
                 "%s,clock=%d,temp_f=%.1f,rh=%.1f,light_pct=%d,species=%s,stage=%s,"
                 "mister=%d,intake=%d,circ=%d,led=%d,led_pct=%u,v=%.2f,ma=%.0f,mw=%.0f",
                 stamp, time_mgr_valid() ? 1 : 0,
                 sensors.sht_valid ? sensors_c_to_f(sensors.temperature_c) : -1.0f,
                 sensors.sht_valid ? sensors.humidity_rh : -1.0f,
                 sensors.light_present ? sensors.light_percent : -1,
                 grow.profile.name[0] ? grow.profile.name : "none",
                 grow_stage_name(grow.stage),
                 outputs.on[OUTPUT_MISTER], outputs.on[OUTPUT_INTAKE],
                 outputs.on[OUTPUT_CIRCULATION], outputs.on[OUTPUT_LED],
                 (unsigned)outputs.led_percent,
                 sensors.ina_valid ? sensors.bus_voltage_v : 0.0f,
                 sensors.ina_valid ? sensors.current_ma : 0.0f,
                 sensors.ina_valid ? sensors.power_mw : 0.0f);
        if (!storage_append_line("/sdcard/myco/logs/environment/today.csv", line)) {
            ESP_LOGW(TAG, "Environment log write failed");
        }
    }
}

void logger_start(void)
{
    xTaskCreate(logger_task, "logger", 4096, NULL, 3, NULL);
}

bool logger_export_csv(void)
{
    if (!storage_sd_mounted()) {
        return false;
    }
    char text[2048];
    if (!storage_read_text("/sdcard/myco/logs/environment/today.csv", text, sizeof(text))) {
        return false;
    }
    return storage_write_atomic("/sdcard/myco/exports/environment.csv", text);
}
