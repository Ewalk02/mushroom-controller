#include "thingspeak.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "fw_version.h"
#include "sensors.h"
#include "storage.h"
#include "time_mgr.h"
#include "wifi_mgr.h"

static const char *TAG = "thingspeak";
static const int HTTP_TIMEOUT_MS = 15000;
static const int64_t FIRST_SEND_DELAY_US = 20LL * 1000000LL;
static const int64_t RETRY_DELAY_US = 120LL * 1000000LL;

static SemaphoreHandle_t s_lock;
static thingspeak_config_t s_cfg;
static bool s_started;
static bool s_send_now;
static int64_t s_next_send_us;
static int64_t s_boot_us;

static void lock(void)
{
    if (s_lock) {
        xSemaphoreTake(s_lock, portMAX_DELAY);
    }
}

static void unlock(void)
{
    if (s_lock) {
        xSemaphoreGive(s_lock);
    }
}

static bool is_alnum(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

bool thingspeak_valid_channel(const char *channel_id)
{
    if (channel_id == NULL || channel_id[0] == '\0') {
        return true;
    }
    size_t n = 0;
    while (channel_id[n]) {
        if (channel_id[n] < '0' || channel_id[n] > '9') {
            return false;
        }
        n++;
        if (n >= THINGSPEAK_CHANNEL_MAX) {
            return false;
        }
    }
    return n > 0;
}

bool thingspeak_valid_key(const char *write_key)
{
    if (write_key == NULL) {
        return false;
    }
    size_t n = 0;
    while (write_key[n]) {
        if (!is_alnum(write_key[n])) {
            return false;
        }
        n++;
        if (n >= THINGSPEAK_KEY_MAX) {
            return false;
        }
    }
    return n >= 8;
}

static void set_status_locked(bool ok, const char *status)
{
    s_cfg.last_ok = ok;
    strncpy(s_cfg.last_status, status ? status : "", sizeof(s_cfg.last_status) - 1);
    s_cfg.last_status[sizeof(s_cfg.last_status) - 1] = '\0';
    if (time_mgr_valid()) {
        time_mgr_format(s_cfg.last_time, sizeof(s_cfg.last_time));
    } else {
        strncpy(s_cfg.last_time, "clock not set", sizeof(s_cfg.last_time) - 1);
        s_cfg.last_time[sizeof(s_cfg.last_time) - 1] = '\0';
    }
}

static void persist_locked(void)
{
    storage_nvs_set_i32("ts_enable", s_cfg.enabled ? 1 : 0);
    storage_nvs_set_str("ts_channel", s_cfg.channel_id);
    storage_nvs_set_str("ts_write_key", s_cfg.write_key);
}

void thingspeak_init(void)
{
    if (s_lock == NULL) {
        s_lock = xSemaphoreCreateMutex();
    }
    memset(&s_cfg, 0, sizeof(s_cfg));
    int32_t enabled = 0;
    if (storage_nvs_get_i32("ts_enable", &enabled) && enabled) {
        s_cfg.enabled = true;
    }
    storage_nvs_get_str("ts_channel", s_cfg.channel_id, sizeof(s_cfg.channel_id));
    storage_nvs_get_str("ts_write_key", s_cfg.write_key, sizeof(s_cfg.write_key));
    s_cfg.key_saved = thingspeak_valid_key(s_cfg.write_key);
    if (!s_cfg.key_saved) {
        s_cfg.write_key[0] = '\0';
        s_cfg.enabled = false;
    }
    if (!thingspeak_valid_channel(s_cfg.channel_id)) {
        s_cfg.channel_id[0] = '\0';
    }
    strncpy(s_cfg.last_status, s_cfg.enabled ? "Waiting for the first report" : "Reporting is off",
            sizeof(s_cfg.last_status) - 1);
    s_boot_us = esp_timer_get_time();
    s_next_send_us = s_boot_us + FIRST_SEND_DELAY_US;
    ESP_LOGI(TAG, "ThingSpeak reporting %s. Channel %s.",
             s_cfg.enabled ? "enabled" : "disabled",
             s_cfg.channel_id[0] ? s_cfg.channel_id : "not set");
}

thingspeak_config_t thingspeak_get(void)
{
    lock();
    thingspeak_config_t copy = s_cfg;
    unlock();
    copy.write_key[0] = '\0';
    return copy;
}

bool thingspeak_save(bool enabled, const char *channel_id, const char *write_key)
{
    const char *channel = channel_id ? channel_id : "";
    if (!thingspeak_valid_channel(channel)) {
        return false;
    }

    lock();
    char key[THINGSPEAK_KEY_MAX];
    strncpy(key, s_cfg.write_key, sizeof(key) - 1);
    key[sizeof(key) - 1] = '\0';
    if (write_key && write_key[0]) {
        if (!thingspeak_valid_key(write_key)) {
            unlock();
            return false;
        }
        strncpy(key, write_key, sizeof(key) - 1);
        key[sizeof(key) - 1] = '\0';
    }
    if (enabled && !thingspeak_valid_key(key)) {
        unlock();
        return false;
    }

    strncpy(s_cfg.channel_id, channel, sizeof(s_cfg.channel_id) - 1);
    s_cfg.channel_id[sizeof(s_cfg.channel_id) - 1] = '\0';
    strncpy(s_cfg.write_key, key, sizeof(s_cfg.write_key) - 1);
    s_cfg.write_key[sizeof(s_cfg.write_key) - 1] = '\0';
    s_cfg.key_saved = thingspeak_valid_key(s_cfg.write_key);
    s_cfg.enabled = enabled && s_cfg.key_saved;
    persist_locked();
    set_status_locked(s_cfg.last_ok, s_cfg.enabled ? "API info saved" : "Reporting is off");
    if (s_cfg.enabled) {
        s_next_send_us = esp_timer_get_time() + FIRST_SEND_DELAY_US;
    }
    unlock();
    ESP_LOGI(TAG, "ThingSpeak settings saved. Reporting %s.", enabled ? "enabled" : "disabled");
    return true;
}

bool thingspeak_set_enabled(bool enabled)
{
    lock();
    if (enabled && !s_cfg.key_saved) {
        unlock();
        return false;
    }
    s_cfg.enabled = enabled;
    persist_locked();
    set_status_locked(s_cfg.last_ok, enabled ? "Reporting enabled" : "Reporting is off");
    if (enabled) {
        s_next_send_us = esp_timer_get_time() + FIRST_SEND_DELAY_US;
    }
    unlock();
    return true;
}

bool thingspeak_clear(void)
{
    lock();
    memset(&s_cfg, 0, sizeof(s_cfg));
    persist_locked();
    set_status_locked(false, "API info cleared");
    s_send_now = false;
    unlock();
    ESP_LOGI(TAG, "ThingSpeak API info cleared");
    return true;
}

void thingspeak_request_now(void)
{
    lock();
    s_send_now = true;
    unlock();
}

static bool post_readings(const char *write_key, const sensor_reading_t *sensors, char *status, size_t status_len)
{
    char body[192];
    int used = snprintf(body, sizeof(body), "api_key=%s", write_key);
    if (used < 0 || used >= (int)sizeof(body)) {
        snprintf(status, status_len, "Could not build the report");
        return false;
    }
    if (sensors->sht_valid) {
        used += snprintf(body + used, sizeof(body) - (size_t)used, "&field1=%.1f&field2=%.1f",
                         sensors->humidity_rh, sensors_c_to_f(sensors->temperature_c));
    }
    if (sensors->light_present) {
        used += snprintf(body + used, sizeof(body) - (size_t)used, "&field3=%d", sensors->light_percent);
    }
    if (used < 0 || used >= (int)sizeof(body)) {
        snprintf(status, status_len, "Could not build the report");
        return false;
    }
    if (!sensors->sht_valid && !sensors->light_present) {
        snprintf(status, status_len, "No valid sensor readings");
        return false;
    }

    esp_http_client_config_t cfg = {
        .url = "https://api.thingspeak.com/update",
        .method = HTTP_METHOD_POST,
        .timeout_ms = HTTP_TIMEOUT_MS,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .keep_alive_enable = false,
    };
    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    if (client == NULL) {
        snprintf(status, status_len, "HTTPS client failed to start");
        return false;
    }

    char ua[48];
    snprintf(ua, sizeof(ua), "MycoChamber/%s", FW_VERSION);
    esp_http_client_set_header(client, "User-Agent", ua);
    esp_http_client_set_header(client, "Content-Type", "application/x-www-form-urlencoded");

    bool ok = false;
    esp_err_t err = esp_http_client_open(client, (int)strlen(body));
    if (err != ESP_OK) {
        snprintf(status, status_len, "Could not reach ThingSpeak");
        ESP_LOGW(TAG, "ThingSpeak open failed: %s", esp_err_to_name(err));
        esp_http_client_cleanup(client);
        return false;
    }

    const int written = esp_http_client_write(client, body, (int)strlen(body));
    if (written < 0) {
        snprintf(status, status_len, "ThingSpeak upload failed");
        ESP_LOGW(TAG, "ThingSpeak write failed");
        esp_http_client_close(client);
        esp_http_client_cleanup(client);
        return false;
    }

    (void)esp_http_client_fetch_headers(client);
    const int http_status = esp_http_client_get_status_code(client);
    char response[24] = {0};
    const int n = esp_http_client_read(client, response, sizeof(response) - 1);
    if (n > 0) {
        response[n] = '\0';
    }
    esp_http_client_close(client);
    esp_http_client_cleanup(client);

    const long entry = strtol(response, NULL, 10);
    if (http_status == 200 && entry > 0) {
        snprintf(status, status_len, "Sent entry %ld", entry);
        ok = true;
        ESP_LOGI(TAG, "ThingSpeak stored entry %ld", entry);
    } else if (http_status == 200) {
        snprintf(status, status_len, "ThingSpeak rejected the update");
        ESP_LOGW(TAG, "ThingSpeak rejected the update");
    } else {
        snprintf(status, status_len, "ThingSpeak HTTP %d", http_status);
        ESP_LOGW(TAG, "ThingSpeak HTTP status %d", http_status);
    }
    return ok;
}

static void send_once(bool manual)
{
    thingspeak_config_t cfg;
    lock();
    cfg = s_cfg;
    s_send_now = false;
    unlock();

    if (!cfg.key_saved) {
        lock();
        set_status_locked(false, "Save a write API key first");
        unlock();
        return;
    }
    if (!cfg.enabled && !manual) {
        return;
    }
    if (!wifi_mgr_connected()) {
        lock();
        set_status_locked(false, "Waiting for Wi-Fi");
        s_next_send_us = esp_timer_get_time() + RETRY_DELAY_US;
        unlock();
        return;
    }

    sensor_reading_t sensors;
    sensors_get(&sensors);
    char status[THINGSPEAK_STATUS_MAX];
    const bool ok = post_readings(cfg.write_key, &sensors, status, sizeof(status));

    lock();
    set_status_locked(ok, status);
    if (ok) {
        s_next_send_us = esp_timer_get_time() + ((int64_t)THINGSPEAK_INTERVAL_S * 1000000LL);
    } else {
        s_next_send_us = esp_timer_get_time() + RETRY_DELAY_US;
    }
    unlock();
}

static void thingspeak_task(void *arg)
{
    (void)arg;
    while (true) {
        bool due = false;
        bool manual = false;
        lock();
        const int64_t now = esp_timer_get_time();
        manual = s_send_now;
        due = s_cfg.enabled && now >= s_next_send_us;
        unlock();
        if (manual || due) {
            send_once(manual);
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

void thingspeak_start(void)
{
    if (s_started) {
        return;
    }
    if (xTaskCreate(thingspeak_task, "thingspeak", 12288, NULL, 3, NULL) != pdPASS) {
        ESP_LOGE(TAG, "ThingSpeak task was not created");
        return;
    }
    s_started = true;
}
