#include "board_config.h"
#include "bsp/esp32_p4_platform.h"
#include "control.h"
#include "crash_log.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "fw_version.h"
#include "grow.h"
#include "light_cal.h"
#include "ntfy.h"
#include "logger.h"
#include "lvgl.h"
#include "ota_mgr.h"
#include "outputs.h"
#include "profiles.h"
#include "safety.h"
#include "sensors.h"
#include "settings.h"
#include "storage.h"
#include "thingspeak.h"
#include "time_mgr.h"
#include "touch_guard.h"
#include "ui.h"
#include "wifi_mgr.h"

static const char *TAG = "chamber";

_Static_assert((int)BOARD_GPIO_I2C_SDA == (int)BSP_I2C_SDA,
               "board_config.h SDA must match the ESP32-P4-WIFI6 display bus");
_Static_assert((int)BOARD_GPIO_I2C_SCL == (int)BSP_I2C_SCL,
               "board_config.h SCL must match the ESP32-P4-WIFI6 display bus");
_Static_assert((int)BOARD_GPIO_LED != (int)BSP_LCD_BACKLIGHT,
               "LED MOSFET GPIO must not be the panel backlight pin");
_Static_assert(BOARD_LIGHT_ADC_FULL_SCALE == 3358,
               "Photoresistor full-scale calibration must stay at the established value");

static void sensor_task(void *arg)
{
    (void)arg;
    while (true) {
        sensors_poll();
        outputs_set_mister_allowed(sensors_ina_present());
        vTaskDelay(pdMS_TO_TICKS(BOARD_SENSOR_PERIOD_MS));
    }
}

static bool start_display(void)
{
    bsp_display_cfg_t cfg = {
        .lv_adapter_cfg = ESP_LV_ADAPTER_DEFAULT_CONFIG(),
        .rotation = ESP_LV_ADAPTER_ROTATE_270,
        .tear_avoid_mode = ESP_LV_ADAPTER_TEAR_AVOID_MODE_DOUBLE_FULL,
        .touch_flags = {
            .swap_xy = 1,
            .mirror_x = 0,
            .mirror_y = 1,
        },
    };

    ESP_LOGI(TAG, "Starting 4-DSI-TOUCH-A in the working landscape orientation. Outputs stay OFF.");
    lv_display_t *display = bsp_display_start_with_config(&cfg);
    if (display == NULL) {
        ESP_LOGE(TAG, "Display init failed. Outputs remain OFF and disarmed.");
        return false;
    }
    ESP_LOGI(TAG, "Display landscape %d x %d",
             (int)lv_display_get_horizontal_resolution(display),
             (int)lv_display_get_vertical_resolution(display));
    if (bsp_display_backlight_on() != ESP_OK) {
        ESP_LOGW(TAG, "Backlight I2C write failed");
    }
    if (!touch_guard_start()) {
        ESP_LOGW(TAG, "Touch guard did not start; using the stock touch reader");
    }
    return true;
}

void app_main(void)
{
    outputs_init();

    ESP_LOGI(TAG, "MYCO CHAMBER");
    ESP_LOGI(TAG, "Firmware %s  hardware %s  partition schema %d",
             FW_VERSION, FW_HARDWARE_TARGET, FW_PARTITION_SCHEMA);
    ESP_LOGI(TAG, "Outputs: mister GPIO%d, LED GPIO%d, intake GPIO%d, circulation GPIO%d, circ fan 2 GPIO%d, spare 1 GPIO%d",
             (int)BOARD_GPIO_MISTER, (int)BOARD_GPIO_LED, (int)BOARD_GPIO_INTAKE,
             (int)BOARD_GPIO_CIRCULATION, (int)BOARD_GPIO_CIRCULATION2, (int)BOARD_GPIO_SPARE1);

    storage_init();
    settings_init();
    thingspeak_init();
    light_cal_init();
    profiles_init();
    grow_init();
    time_mgr_init();
    crash_log_capture();
    ntfy_init();

    sensors_init();
    outputs_set_mister_allowed(sensors_ina_present());
    outputs_set_circ2_allowed(settings_get().circ2_installed);
    xTaskCreate(sensor_task, "sensors", 6144, NULL, 4, NULL);

    wifi_mgr_init();
    wifi_mgr_start();
    /* Hosted Wi-Fi owns SDIO slot 1. Mount the card after that host is up
     * so slot 0 remains available for the microSD. */
    vTaskDelay(pdMS_TO_TICKS(200));
    storage_mount_sd();
    crash_log_poll();
    light_cal_backup();
    profiles_init();

    const bool display_ok = start_display();
    outputs_reclaim();

    bool ui_ok = false;
    if (display_ok) {
        ui_ok = ui_create();
    }
    if (ui_ok) {
        outputs_arm();
    } else {
        ESP_LOGW(TAG, "UI failed. Outputs stay OFF.");
    }

    control_start();
    logger_start();
    safety_start();
    ota_mgr_start();
    ota_mgr_boot_confirm();
    thingspeak_start();
    ntfy_start();
}
