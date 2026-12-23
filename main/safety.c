#include "safety.h"

#include "control.h"
#include "crash_log.h"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "net_api.h"
#include "outputs.h"
#include "sensors.h"
#include "time_mgr.h"
#include "ui.h"
#include "wifi_mgr.h"

static const char *TAG = "safety";

static void safety_task(void *arg)
{
    (void)arg;
    const bool watched = esp_task_wdt_add(NULL) == ESP_OK;
    if (!watched) {
        ESP_LOGW(TAG, "Safety task is not subscribed to the task watchdog");
    }

    while (true) {
        outputs_service();
        outputs_set_mister_allowed(sensors_ina_present());
        time_mgr_poll();
        crash_log_poll();
        if (wifi_mgr_connected()) {
            net_api_start();
        }
        ui_refresh();
        if (watched) {
            esp_task_wdt_reset();
        }
        vTaskDelay(pdMS_TO_TICKS(250));
    }
}

void safety_start(void)
{
    const esp_task_wdt_config_t wdt = {
        .timeout_ms = 10000,
        .idle_core_mask = (1U << 0) | (1U << 1),
        .trigger_panic = true,
    };
    esp_err_t err = esp_task_wdt_reconfigure(&wdt);
    if (err == ESP_ERR_INVALID_STATE) {
        err = esp_task_wdt_init(&wdt);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Task watchdog setup failed: %s", esp_err_to_name(err));
    }

    if (xTaskCreate(safety_task, "safety", 6144, NULL, 6, NULL) != pdPASS) {
        ESP_LOGE(TAG, "Safety task was not created");
    }
}
