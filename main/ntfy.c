#include "ntfy.h"

#include <stdio.h>
#include <string.h>

#include "board_config.h"
#include "control.h"
#include "crash_log.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "fw_version.h"
#include "grow.h"
#include "outputs.h"
#include "sensors.h"
#include "settings.h"
#include "storage.h"
#include "time_mgr.h"
#include "wifi_mgr.h"

static const char *TAG = "ntfy";
static const int HTTP_TIMEOUT_MS = 15000;
static const int64_t RETRY_DELAY_US = 30LL * 1000000LL;
static const int64_t HUMIDITY_HOLD_US = 10LL * 60LL * 1000000LL;
static const int64_t DEW_HOLD_US = 180LL * 1000000LL;
#define QUEUE_MAX 4

typedef struct {
    char title[48];
    char body[160];
    int priority;
} ntfy_msg_t;

static SemaphoreHandle_t s_lock;
static ntfy_config_t s_cfg;
static char s_token[NTFY_TOKEN_MAX];
static bool s_started;
static bool s_send_test;
static ntfy_msg_t s_queue[QUEUE_MAX];
static int s_queue_len;
static int64_t s_next_send_us;

static int64_t s_mister_since_us;
static int64_t s_dew_since_us;
static int64_t s_humidity_since_us;
static int64_t s_alert_sent_us[NTFY_ALERT_COUNT];
static int s_crash_seen;
static grow_run_t s_last_run = GROW_IDLE;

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

static bool topic_char_ok(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
           c == '-' || c == '_';
}

bool ntfy_valid_topic(const char *topic)
{
    if (topic == NULL || topic[0] == '\0') {
        return false;
    }
    size_t n = 0;
    while (topic[n]) {
        if (!topic_char_ok(topic[n])) {
            return false;
        }
        n++;
        if (n >= NTFY_TOPIC_MAX) {
            return false;
        }
    }
    return n >= 4;
}

bool ntfy_valid_repeat_min(int minutes)
{
    return minutes >= NTFY_REPEAT_MIN_MIN && minutes <= NTFY_REPEAT_MIN_MAX;
}

const char *ntfy_alert_name(ntfy_alert_t alert)
{
    switch (alert) {
    case NTFY_ALERT_MISTER: return "Mister";
    case NTFY_ALERT_DEW: return "Dew point";
    case NTFY_ALERT_HUMIDITY: return "Humidity";
    case NTFY_ALERT_PAUSE: return "Grow paused";
    case NTFY_ALERT_FAULT: return "Chamber fault";
    case NTFY_ALERT_CRASH: return "Crash";
    default: return "Alert";
    }
}

int ntfy_alerts_enabled_count(const ntfy_config_t *cfg)
{
    int count = 0;
    if (cfg == NULL) {
        return 0;
    }
    for (int i = 0; i < NTFY_ALERT_COUNT; i++) {
        if (cfg->alert_on[i]) {
            count++;
        }
    }
    return count;
}

bool ntfy_valid_token(const char *token)
{
    if (token == NULL || token[0] == '\0') {
        return true;
    }
    size_t n = 0;
    while (token[n]) {
        const char c = token[n];
        if (c < 33 || c > 126) {
            return false;
        }
        n++;
        if (n >= NTFY_TOKEN_MAX) {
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

static const char *alert_key(ntfy_alert_t alert)
{
    switch (alert) {
    case NTFY_ALERT_MISTER: return "ntfy_mister";
    case NTFY_ALERT_DEW: return "ntfy_dew";
    case NTFY_ALERT_HUMIDITY: return "ntfy_humid";
    case NTFY_ALERT_PAUSE: return "ntfy_pause";
    case NTFY_ALERT_FAULT: return "ntfy_fault";
    case NTFY_ALERT_CRASH: return "ntfy_cr_en";
    default: return NULL;
    }
}

static void defaults_alerts(void)
{
    for (int i = 0; i < NTFY_ALERT_COUNT; i++) {
        s_cfg.alert_on[i] = true;
    }
    s_cfg.repeat_min = NTFY_REPEAT_MIN_DEFAULT;
}

static void persist_locked(void)
{
    storage_nvs_set_i32("ntfy_enable", s_cfg.enabled ? 1 : 0);
    storage_nvs_set_str("ntfy_topic", s_cfg.topic);
    storage_nvs_set_str("ntfy_token", s_token);
    storage_nvs_set_i32("ntfy_crash", s_crash_seen);
    storage_nvs_set_i32("ntfy_repeat", s_cfg.repeat_min);
    for (int i = 0; i < NTFY_ALERT_COUNT; i++) {
        const char *key = alert_key((ntfy_alert_t)i);
        if (key) {
            storage_nvs_set_i32(key, s_cfg.alert_on[i] ? 1 : 0);
        }
    }
}

static void make_topic(char *out, size_t len)
{
    snprintf(out, len, "myco-%08lx", (unsigned long)esp_random());
}

static void queue_locked(const char *title, const char *body, int priority)
{
    if (s_queue_len >= QUEUE_MAX) {
        memmove(&s_queue[0], &s_queue[1], sizeof(s_queue[0]) * (QUEUE_MAX - 1));
        s_queue_len = QUEUE_MAX - 1;
    }
    ntfy_msg_t *msg = &s_queue[s_queue_len++];
    strncpy(msg->title, title ? title : "Myco Chamber", sizeof(msg->title) - 1);
    msg->title[sizeof(msg->title) - 1] = '\0';
    strncpy(msg->body, body ? body : "", sizeof(msg->body) - 1);
    msg->body[sizeof(msg->body) - 1] = '\0';
    msg->priority = priority;
    s_next_send_us = 0;
}

void ntfy_init(void)
{
    if (s_lock == NULL) {
        s_lock = xSemaphoreCreateMutex();
    }
    memset(&s_cfg, 0, sizeof(s_cfg));
    memset(s_token, 0, sizeof(s_token));
    memset(s_alert_sent_us, 0, sizeof(s_alert_sent_us));
    s_queue_len = 0;
    s_send_test = false;
    defaults_alerts();

    int32_t enabled = 0;
    if (storage_nvs_get_i32("ntfy_enable", &enabled) && enabled) {
        s_cfg.enabled = true;
    }
    storage_nvs_get_str("ntfy_topic", s_cfg.topic, sizeof(s_cfg.topic));
    storage_nvs_get_str("ntfy_token", s_token, sizeof(s_token));
    if (!ntfy_valid_topic(s_cfg.topic)) {
        make_topic(s_cfg.topic, sizeof(s_cfg.topic));
        storage_nvs_set_str("ntfy_topic", s_cfg.topic);
    }
    s_cfg.topic_saved = ntfy_valid_topic(s_cfg.topic);
    s_cfg.token_saved = s_token[0] != '\0' && ntfy_valid_token(s_token);
    if (!s_cfg.token_saved) {
        s_token[0] = '\0';
    }
    if (!s_cfg.topic_saved) {
        s_cfg.enabled = false;
    }
    int32_t repeat = NTFY_REPEAT_MIN_DEFAULT;
    if (storage_nvs_get_i32("ntfy_repeat", &repeat) && ntfy_valid_repeat_min((int)repeat)) {
        s_cfg.repeat_min = (int)repeat;
    }
    for (int i = 0; i < NTFY_ALERT_COUNT; i++) {
        int32_t on = 1;
        const char *key = alert_key((ntfy_alert_t)i);
        if (key && storage_nvs_get_i32(key, &on)) {
            s_cfg.alert_on[i] = on != 0;
        }
    }
    strncpy(s_cfg.last_status, s_cfg.enabled ? "Waiting for the next alert" : "Alerts are off",
            sizeof(s_cfg.last_status) - 1);
    int32_t seen = 0;
    if (storage_nvs_get_i32("ntfy_crash", &seen) && seen > 0) {
        s_crash_seen = (int)seen;
    } else {
        s_crash_seen = crash_log_count();
        storage_nvs_set_i32("ntfy_crash", s_crash_seen);
    }
    ESP_LOGI(TAG, "ntfy alerts %s. Topic %s.",
             s_cfg.enabled ? "enabled" : "disabled",
             s_cfg.topic[0] ? s_cfg.topic : "not set");
}

ntfy_config_t ntfy_get(void)
{
    lock();
    ntfy_config_t copy = s_cfg;
    unlock();
    return copy;
}

bool ntfy_save(bool enabled, const char *topic, const char *token)
{
    if (!ntfy_valid_topic(topic)) {
        return false;
    }
    lock();
    char keep[NTFY_TOKEN_MAX];
    strncpy(keep, s_token, sizeof(keep) - 1);
    keep[sizeof(keep) - 1] = '\0';
    if (token && token[0]) {
        if (!ntfy_valid_token(token)) {
            unlock();
            return false;
        }
        strncpy(keep, token, sizeof(keep) - 1);
        keep[sizeof(keep) - 1] = '\0';
    }
    strncpy(s_cfg.topic, topic, sizeof(s_cfg.topic) - 1);
    s_cfg.topic[sizeof(s_cfg.topic) - 1] = '\0';
    strncpy(s_token, keep, sizeof(s_token) - 1);
    s_token[sizeof(s_token) - 1] = '\0';
    s_cfg.topic_saved = true;
    s_cfg.token_saved = s_token[0] != '\0';
    s_cfg.enabled = enabled;
    persist_locked();
    set_status_locked(s_cfg.last_ok, s_cfg.enabled ? "Alert settings saved" : "Alerts are off");
    unlock();
    ESP_LOGI(TAG, "ntfy settings saved. Alerts %s.", enabled ? "enabled" : "disabled");
    return true;
}

bool ntfy_set_alert(ntfy_alert_t alert, bool enabled)
{
    if (alert < 0 || alert >= NTFY_ALERT_COUNT) {
        return false;
    }
    lock();
    s_cfg.alert_on[alert] = enabled;
    persist_locked();
    set_status_locked(s_cfg.last_ok, enabled ? "Alert type enabled" : "Alert type disabled");
    unlock();
    return true;
}

bool ntfy_set_all_alerts(bool enabled)
{
    lock();
    for (int i = 0; i < NTFY_ALERT_COUNT; i++) {
        s_cfg.alert_on[i] = enabled;
    }
    persist_locked();
    set_status_locked(s_cfg.last_ok, enabled ? "All alert types enabled" : "All alert types disabled");
    unlock();
    return true;
}

bool ntfy_set_repeat_min(int minutes)
{
    if (!ntfy_valid_repeat_min(minutes)) {
        return false;
    }
    lock();
    s_cfg.repeat_min = minutes;
    persist_locked();
    set_status_locked(s_cfg.last_ok, "Alert wait time saved");
    unlock();
    return true;
}

bool ntfy_set_enabled(bool enabled)
{
    lock();
    if (enabled && !s_cfg.topic_saved) {
        unlock();
        return false;
    }
    s_cfg.enabled = enabled;
    persist_locked();
    set_status_locked(s_cfg.last_ok, enabled ? "Alerts enabled" : "Alerts are off");
    unlock();
    return true;
}

bool ntfy_clear(void)
{
    lock();
    memset(&s_cfg, 0, sizeof(s_cfg));
    memset(s_token, 0, sizeof(s_token));
    memset(s_alert_sent_us, 0, sizeof(s_alert_sent_us));
    make_topic(s_cfg.topic, sizeof(s_cfg.topic));
    s_cfg.topic_saved = true;
    defaults_alerts();
    persist_locked();
    set_status_locked(false, "Alert settings cleared");
    s_queue_len = 0;
    s_send_test = false;
    unlock();
    ESP_LOGI(TAG, "ntfy settings cleared");
    return true;
}

void ntfy_request_test(void)
{
    lock();
    s_send_test = true;
    unlock();
}

static bool post_message(const char *topic, const char *token, const ntfy_msg_t *msg,
                         char *status, size_t status_len)
{
    char url[96];
    snprintf(url, sizeof(url), "https://%s/%s", NTFY_SERVER_HOST, topic);

    esp_http_client_config_t cfg = {
        .url = url,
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
    char priority[12];
    const int level = (msg->priority >= 1 && msg->priority <= 5) ? msg->priority : 3;
    snprintf(priority, sizeof(priority), "%d", level);
    esp_http_client_set_header(client, "User-Agent", ua);
    esp_http_client_set_header(client, "Title", msg->title);
    esp_http_client_set_header(client, "Priority", priority);
    esp_http_client_set_header(client, "Tags", "mushroom");
    if (token && token[0]) {
        char auth[96];
        snprintf(auth, sizeof(auth), "Bearer %s", token);
        esp_http_client_set_header(client, "Authorization", auth);
    }

    bool ok = false;
    const int body_len = (int)strlen(msg->body);
    esp_err_t err = esp_http_client_open(client, body_len);
    if (err != ESP_OK) {
        snprintf(status, status_len, "Could not reach ntfy");
        ESP_LOGW(TAG, "ntfy open failed: %s", esp_err_to_name(err));
        esp_http_client_cleanup(client);
        return false;
    }
    if (body_len > 0 && esp_http_client_write(client, msg->body, body_len) < 0) {
        snprintf(status, status_len, "ntfy upload failed");
        esp_http_client_close(client);
        esp_http_client_cleanup(client);
        return false;
    }

    (void)esp_http_client_fetch_headers(client);
    const int http_status = esp_http_client_get_status_code(client);
    esp_http_client_close(client);
    esp_http_client_cleanup(client);

    if (http_status >= 200 && http_status < 300) {
        snprintf(status, status_len, "Sent to ntfy");
        ok = true;
        ESP_LOGI(TAG, "ntfy posted %s", msg->title);
    } else {
        snprintf(status, status_len, "ntfy HTTP %d", http_status);
        ESP_LOGW(TAG, "ntfy HTTP status %d", http_status);
    }
    return ok;
}

static bool cooldown_ready(ntfy_alert_t alert, int64_t now, int repeat_min)
{
    const int64_t wait_us = (int64_t)repeat_min * 60LL * 1000000LL;
    if (s_alert_sent_us[alert] != 0 && (now - s_alert_sent_us[alert]) < wait_us) {
        return false;
    }
    s_alert_sent_us[alert] = now;
    return true;
}

static bool alert_allowed(const ntfy_config_t *cfg, ntfy_alert_t alert)
{
    return cfg->enabled && cfg->alert_on[alert];
}

static void watch_alerts(void)
{
    ntfy_config_t cfg;
    lock();
    cfg = s_cfg;
    unlock();
    if (!cfg.enabled) {
        const int crashes = crash_log_count();
        if (crashes > s_crash_seen) {
            s_crash_seen = crashes;
            storage_nvs_set_i32("ntfy_crash", s_crash_seen);
        }
        s_last_run = grow_get().run;
        return;
    }

    const int64_t now = esp_timer_get_time();
    const grow_session_t grow = grow_get();
    sensor_reading_t sensors;
    output_status_t outputs;
    sensors_get(&sensors);
    outputs_get_status(&outputs);
    const settings_t settings = settings_get();
    const control_status_t control = control_get();

    const bool mister_low = outputs.on[OUTPUT_MISTER] && sensors.ina_valid &&
                            sensors.current_ma < (float)BOARD_MISTER_LOW_CURRENT_MA;
    if (mister_low) {
        if (s_mister_since_us == 0) {
            s_mister_since_us = now;
        }
    } else {
        s_mister_since_us = 0;
    }
    const bool mister_alert = mister_low && s_mister_since_us > 0 &&
                              (now - s_mister_since_us) >= 3000000;

    bool dew_alert = false;
    if (grow.run == GROW_ACTIVE && sensors.sht_valid) {
        const float temp_f = sensors_c_to_f(sensors.temperature_c);
        const bool temp_too_low = temp_f < (float)grow.profile.temp_low_f;
        const bool humidity_short = sensors.humidity_rh < (float)settings.rh_low;
        if (temp_too_low && humidity_short) {
            if (s_dew_since_us == 0) {
                s_dew_since_us = now;
            }
            dew_alert = (now - s_dew_since_us) >= DEW_HOLD_US;
        } else {
            s_dew_since_us = 0;
        }
    } else {
        s_dew_since_us = 0;
    }

    const bool humidity_out = grow.run == GROW_ACTIVE && sensors.sht_valid &&
                              (sensors.humidity_rh < (float)settings.rh_low ||
                               sensors.humidity_rh > (float)settings.rh_high);
    if (humidity_out) {
        if (s_humidity_since_us == 0) {
            s_humidity_since_us = now;
        }
    } else {
        s_humidity_since_us = 0;
    }
    const bool humidity_alert = humidity_out && s_humidity_since_us > 0 &&
                                (now - s_humidity_since_us) >= HUMIDITY_HOLD_US;

    const bool paused = grow.run == GROW_PAUSED;
    const bool fault = control.state == APP_FAULT;
    const int crashes = crash_log_count();

    char body[160];
    lock();
    cfg = s_cfg;
    if (alert_allowed(&cfg, NTFY_ALERT_MISTER) && mister_alert &&
        cooldown_ready(NTFY_ALERT_MISTER, now, cfg.repeat_min)) {
        snprintf(body, sizeof(body), "Mister is commanded on at %.0f mA. Check the water level.",
                 sensors.current_ma);
        queue_locked("Mister warning", body, 4);
    }
    if (alert_allowed(&cfg, NTFY_ALERT_DEW) && dew_alert &&
        cooldown_ready(NTFY_ALERT_DEW, now, cfg.repeat_min)) {
        snprintf(body, sizeof(body),
                 "Temperature is too low to reach the humidity setpoint. Chamber is %.1f F, %.1f %%RH.",
                 sensors_c_to_f(sensors.temperature_c), sensors.humidity_rh);
        queue_locked("Dew point warning", body, 4);
    }
    if (alert_allowed(&cfg, NTFY_ALERT_HUMIDITY) && humidity_alert &&
        cooldown_ready(NTFY_ALERT_HUMIDITY, now, cfg.repeat_min)) {
        snprintf(body, sizeof(body), "Humidity is %.1f %%RH, outside the %d-%d %% band.",
                 sensors.humidity_rh, settings.rh_low, settings.rh_high);
        queue_locked("Humidity out of range", body, 3);
    }
    if (alert_allowed(&cfg, NTFY_ALERT_PAUSE) && paused &&
        cooldown_ready(NTFY_ALERT_PAUSE, now, cfg.repeat_min)) {
        queue_locked(s_last_run == GROW_ACTIVE ? "Grow paused" : "Grow still paused",
                     s_last_run == GROW_ACTIVE ? "The active grow was paused." : "The grow is still paused.",
                     s_last_run == GROW_ACTIVE ? 4 : 3);
    }
    if (alert_allowed(&cfg, NTFY_ALERT_FAULT) && fault &&
        cooldown_ready(NTFY_ALERT_FAULT, now, cfg.repeat_min)) {
        snprintf(body, sizeof(body), "%s", control.fault[0] ? control.fault : "Chamber fault");
        queue_locked("Chamber fault", body, 5);
    }
    if (crashes > s_crash_seen) {
        if (alert_allowed(&cfg, NTFY_ALERT_CRASH) &&
            cooldown_ready(NTFY_ALERT_CRASH, now, cfg.repeat_min)) {
            crash_log_item_t item;
            if (crash_log_get(0, &item)) {
                snprintf(body, sizeof(body), "Crash %d: %s at %s", item.number, item.reason, item.time);
            } else {
                snprintf(body, sizeof(body), "A crash was recorded.");
            }
            queue_locked("Controller crash", body, 5);
        }
        s_crash_seen = crashes;
        storage_nvs_set_i32("ntfy_crash", s_crash_seen);
    }
    s_last_run = grow.run;
    unlock();
}

static void send_next(void)
{
    ntfy_config_t cfg;
    char token[NTFY_TOKEN_MAX];
    ntfy_msg_t msg;
    bool test = false;

    lock();
    cfg = s_cfg;
    strncpy(token, s_token, sizeof(token) - 1);
    token[sizeof(token) - 1] = '\0';
    test = s_send_test;
    if (test) {
        s_send_test = false;
        strncpy(msg.title, "Myco Chamber test", sizeof(msg.title) - 1);
        strncpy(msg.body, "ntfy alerts are working on this chamber.", sizeof(msg.body) - 1);
        msg.priority = 3;
    } else if (s_queue_len > 0) {
        msg = s_queue[0];
        memmove(&s_queue[0], &s_queue[1], sizeof(s_queue[0]) * (size_t)(s_queue_len - 1));
        s_queue_len--;
    } else {
        unlock();
        return;
    }
    unlock();

    if (!cfg.topic_saved) {
        lock();
        set_status_locked(false, "Save a topic first");
        unlock();
        return;
    }
    if (!cfg.enabled && !test) {
        return;
    }
    if (!wifi_mgr_connected()) {
        lock();
        set_status_locked(false, "Waiting for Wi-Fi");
        if (!test) {
            queue_locked(msg.title, msg.body, msg.priority);
        } else {
            s_send_test = true;
        }
        s_next_send_us = esp_timer_get_time() + RETRY_DELAY_US;
        unlock();
        return;
    }

    char status[NTFY_STATUS_MAX];
    const bool ok = post_message(cfg.topic, token, &msg, status, sizeof(status));
    lock();
    set_status_locked(ok, status);
    if (!ok) {
        if (test) {
            s_send_test = true;
        } else {
            queue_locked(msg.title, msg.body, msg.priority);
        }
        s_next_send_us = esp_timer_get_time() + RETRY_DELAY_US;
    }
    unlock();
}

static void ntfy_task(void *arg)
{
    (void)arg;
    while (true) {
        watch_alerts();
        bool due = false;
        lock();
        const int64_t now = esp_timer_get_time();
        due = (s_send_test || s_queue_len > 0) && now >= s_next_send_us;
        unlock();
        if (due) {
            send_next();
        }
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

void ntfy_start(void)
{
    if (s_started) {
        return;
    }
    if (xTaskCreate(ntfy_task, "ntfy", 12288, NULL, 3, NULL) != pdPASS) {
        ESP_LOGE(TAG, "ntfy task was not created");
        return;
    }
    s_started = true;
}
