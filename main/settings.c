#include "settings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "esp_random.h"
#include "grow.h"
#include "logger.h"
#include "ntfy.h"
#include "storage.h"
#include "thingspeak.h"

static const char *TAG = "settings";
static settings_t s_settings;
static char s_password[65];
static char s_token[17];

static void defaults(settings_t *s)
{
    memset(s, 0, sizeof(*s));
    s->rh_low = 88;
    s->rh_high = 93;
    s->rh_cutoff = 95;
    s->mist_max_s = 60;
    s->mist_min_off_s = 30;
    s->mist_purge_s = 10;
    s->intake_on_s = 45;
    s->intake_every_s = 1800;
    s->circ_on_s = 30;
    s->circ_every_s = 300;
    s->led_on_min = 7 * 60;
    s->led_off_min = 19 * 60;
    s->led_brightness = 80;
    s->led_fade = true;
    s->circ2_installed = false;
    s->auto_stage = false;
    strncpy(s->timezone, "CST6CDT,M3.2.0,M11.1.0", sizeof(s->timezone) - 1);
}

static bool valid(const settings_t *s)
{
    return s->rh_low >= 50 && s->rh_low < s->rh_high && s->rh_high <= s->rh_cutoff &&
           s->rh_cutoff <= 98 && s->mist_max_s >= 10 && s->mist_max_s <= 180 &&
           s->mist_min_off_s >= 10 && s->led_brightness >= 0 && s->led_brightness <= 100 &&
           s->intake_every_s >= 60 && s->circ_every_s >= 60;
}

static void to_json(const settings_t *s, char *out, size_t len)
{
    snprintf(out, len,
             "{\"rh_low\":%d,\"rh_high\":%d,\"rh_cutoff\":%d,\"mist_max_s\":%d,"
             "\"mist_min_off_s\":%d,\"mist_purge_s\":%d,\"intake_on_s\":%d,\"intake_every_s\":%d,"
             "\"circ_on_s\":%d,\"circ_every_s\":%d,\"led_on_min\":%d,\"led_off_min\":%d,"
             "\"led_brightness\":%d,\"led_fade\":%d,\"circ2\":%d,\"auto_stage\":%d,"
             "\"tz\":\"%s\",\"setup\":%d}",
             s->rh_low, s->rh_high, s->rh_cutoff, s->mist_max_s, s->mist_min_off_s, s->mist_purge_s,
             s->intake_on_s, s->intake_every_s, s->circ_on_s, s->circ_every_s, s->led_on_min,
             s->led_off_min, s->led_brightness, s->led_fade ? 1 : 0, s->circ2_installed ? 1 : 0,
             s->auto_stage ? 1 : 0, s->timezone, s->setup_done ? 1 : 0);
}

static int json_int(const char *json, const char *key, int fallback)
{
    char pattern[40];
    snprintf(pattern, sizeof(pattern), "\"%s\":", key);
    const char *p = strstr(json, pattern);
    if (p == NULL) {
        return fallback;
    }
    return atoi(p + strlen(pattern));
}

static void json_str(const char *json, const char *key, char *out, size_t len)
{
    char pattern[40];
    snprintf(pattern, sizeof(pattern), "\"%s\":\"", key);
    const char *p = strstr(json, pattern);
    if (p == NULL) {
        return;
    }
    p += strlen(pattern);
    size_t i = 0;
    while (p[i] && p[i] != '"' && i + 1 < len) {
        out[i] = p[i];
        i++;
    }
    out[i] = '\0';
}

static void from_json(settings_t *s, const char *json)
{
    s->rh_low = json_int(json, "rh_low", s->rh_low);
    s->rh_high = json_int(json, "rh_high", s->rh_high);
    s->rh_cutoff = json_int(json, "rh_cutoff", s->rh_cutoff);
    s->mist_max_s = json_int(json, "mist_max_s", s->mist_max_s);
    s->mist_min_off_s = json_int(json, "mist_min_off_s", s->mist_min_off_s);
    s->mist_purge_s = json_int(json, "mist_purge_s", s->mist_purge_s);
    s->intake_on_s = json_int(json, "intake_on_s", s->intake_on_s);
    s->intake_every_s = json_int(json, "intake_every_s", s->intake_every_s);
    s->circ_on_s = json_int(json, "circ_on_s", s->circ_on_s);
    s->circ_every_s = json_int(json, "circ_every_s", s->circ_every_s);
    s->led_on_min = json_int(json, "led_on_min", s->led_on_min);
    s->led_off_min = json_int(json, "led_off_min", s->led_off_min);
    s->led_brightness = json_int(json, "led_brightness", s->led_brightness);
    s->led_fade = json_int(json, "led_fade", s->led_fade) != 0;
    s->circ2_installed = json_int(json, "circ2", 0) != 0;
    s->auto_stage = json_int(json, "auto_stage", 0) != 0;
    s->setup_done = json_int(json, "setup", 0) != 0;
    json_str(json, "tz", s->timezone, sizeof(s->timezone));
}

void settings_init(void)
{
    defaults(&s_settings);
    char json[768];
    if (storage_nvs_get_str("settings_json", json, sizeof(json))) {
        from_json(&s_settings, json);
    } else if (storage_sd_mounted() &&
               storage_read_text("/sdcard/myco/config/settings.json", json, sizeof(json))) {
        from_json(&s_settings, json);
    }
    if (!valid(&s_settings)) {
        ESP_LOGW(TAG, "Saved settings were invalid; using safe defaults");
        defaults(&s_settings);
    }

    if (!storage_nvs_get_str("wifi_ssid", s_settings.wifi_ssid, sizeof(s_settings.wifi_ssid))) {
        s_settings.wifi_ssid[0] = '\0';
    }
    s_settings.wifi_configured = s_settings.wifi_ssid[0] != '\0';
    int32_t setup_done = 0;
    if (storage_nvs_get_i32("setup_done", &setup_done) && setup_done) {
        s_settings.setup_done = true;
    }
    if (s_settings.wifi_configured) {
        s_settings.setup_done = true;
    }
    if (!storage_nvs_get_str("wifi_pass", s_password, sizeof(s_password))) {
        s_password[0] = '\0';
    }
    if (!storage_nvs_get_str("api_token", s_token, sizeof(s_token))) {
        snprintf(s_token, sizeof(s_token), "%08lx%08lx",
                 (unsigned long)esp_random(), (unsigned long)esp_random());
        storage_nvs_set_str("api_token", s_token);
    }
    ESP_LOGI(TAG, "Settings loaded. Wi-Fi %s. Circ fan 2 %s.",
             s_settings.wifi_configured ? "configured" : "not configured",
             s_settings.circ2_installed ? "marked installed" : "disabled");
}

settings_t settings_get(void)
{
    return s_settings;
}

bool settings_flush(void)
{
    return settings_save(&s_settings);
}

bool settings_save_quiet(const settings_t *settings)
{
    if (settings == NULL || !valid(settings)) {
        ESP_LOGE(TAG, "Rejected invalid settings");
        return false;
    }
    settings_t next = *settings;
    next.wifi_configured = s_settings.wifi_configured;
    strncpy(next.wifi_ssid, s_settings.wifi_ssid, sizeof(next.wifi_ssid) - 1);

    char json[768];
    to_json(&next, json, sizeof(json));
    if (!storage_nvs_set_str("settings_json", json)) {
        return false;
    }
    if (storage_sd_mounted()) {
        storage_write_atomic("/sdcard/myco/config/settings.json", json);
        storage_write_atomic("/sdcard/myco/backups/settings_backup.json", json);
    }
    s_settings = next;
    ESP_LOGI(TAG, "Settings saved");
    return true;
}

bool settings_save(const settings_t *settings)
{
    const settings_t before = s_settings;
    if (!settings_save_quiet(settings)) {
        return false;
    }
    if (grow_get().run != GROW_IDLE) {
        logger_log_settings_change(&before, &s_settings);
    }
    return true;
}

bool settings_mark_setup_done(void)
{
    s_settings.setup_done = true;
    if (!storage_nvs_set_i32("setup_done", 1)) {
        return false;
    }
    return settings_save(&s_settings);
}

bool settings_set_wifi(const char *ssid, const char *password)
{
    if (ssid == NULL || ssid[0] == '\0') {
        return false;
    }
    if (!storage_nvs_set_str("wifi_ssid", ssid) ||
        !storage_nvs_set_str("wifi_pass", password ? password : "")) {
        return false;
    }
    strncpy(s_settings.wifi_ssid, ssid, sizeof(s_settings.wifi_ssid) - 1);
    strncpy(s_password, password ? password : "", sizeof(s_password) - 1);
    s_settings.wifi_configured = true;
    ESP_LOGI(TAG, "Wi-Fi credentials saved for SSID %s", s_settings.wifi_ssid);
    return true;
}

bool settings_get_wifi_password(char *out, int out_len)
{
    if (out == NULL || out_len <= 0) {
        return false;
    }
    strncpy(out, s_password, (size_t)out_len - 1);
    out[out_len - 1] = '\0';
    return s_password[0] != '\0' || s_settings.wifi_configured;
}

void settings_clear_wifi(void)
{
    storage_nvs_set_str("wifi_ssid", "");
    storage_nvs_set_str("wifi_pass", "");
    s_settings.wifi_ssid[0] = '\0';
    s_password[0] = '\0';
    s_settings.wifi_configured = false;
}

bool settings_factory_reset(void)
{
    if (!storage_nvs_erase_user()) {
        return false;
    }
    defaults(&s_settings);
    s_password[0] = '\0';
    thingspeak_init();
    ntfy_init();
    ESP_LOGW(TAG, "Factory reset completed. Photoresistor calibration was preserved.");
    return settings_save(&s_settings);
}

const char *settings_api_token(void)
{
    return s_token;
}
