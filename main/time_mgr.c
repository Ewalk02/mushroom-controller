#include "time_mgr.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "esp_sntp.h"
#include "settings.h"
#include "storage.h"

static const char *TAG = "time";
static bool s_sntp_started;
static bool s_synced;
static bool s_manual;
static time_t s_last_sync;

static bool year_ok(time_t now)
{
    struct tm tm_now;
    localtime_r(&now, &tm_now);
    return (tm_now.tm_year + 1900) >= 2024;
}

void time_mgr_init(void)
{
    const settings_t settings = settings_get();
    time_mgr_set_timezone(settings.timezone);
    s_synced = false;
    s_manual = false;
    ESP_LOGI(TAG, "Clock starts unsynced after power loss until NTP or manual set");
}

void time_mgr_set_timezone(const char *tz)
{
    if (tz == NULL || tz[0] == '\0') {
        return;
    }
    setenv("TZ", tz, 1);
    tzset();
}

void time_mgr_start_sntp(void)
{
    if (s_sntp_started) {
        return;
    }
    esp_sntp_config_t config = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    if (esp_netif_sntp_init(&config) == ESP_OK) {
        s_sntp_started = true;
        ESP_LOGI(TAG, "SNTP started");
    }
}

void time_mgr_poll(void)
{
    const time_t now = time(NULL);
    if (year_ok(now) && s_sntp_started && esp_sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED) {
        s_synced = true;
        s_last_sync = now;
        char stamp[32];
        snprintf(stamp, sizeof(stamp), "%lld", (long long)now);
        storage_nvs_set_str("clock_meta", stamp);
    }
}

bool time_mgr_valid(void)
{
    return year_ok(time(NULL)) && (s_synced || s_manual);
}

bool time_mgr_synced(void)
{
    return s_synced;
}

void time_mgr_format(char *out, size_t len)
{
    if (!time_mgr_valid()) {
        snprintf(out, len, "CLOCK NOT SYNCED");
        return;
    }
    const time_t now = time(NULL);
    struct tm tm_now;
    localtime_r(&now, &tm_now);
    strftime(out, len, "%Y-%m-%d %H:%M", &tm_now);
}

bool time_mgr_set_manual(int year, int month, int day, int hour, int minute)
{
    if (year < 2024 || month < 1 || month > 12 || day < 1 || day > 31 ||
        hour < 0 || hour > 23 || minute < 0 || minute > 59) {
        return false;
    }
    struct tm tm_now = {
        .tm_year = year - 1900,
        .tm_mon = month - 1,
        .tm_mday = day,
        .tm_hour = hour,
        .tm_min = minute,
    };
    const time_t epoch = mktime(&tm_now);
    if (epoch < 0) {
        return false;
    }
    struct timeval tv = {.tv_sec = epoch, .tv_usec = 0};
    if (settimeofday(&tv, NULL) != 0) {
        return false;
    }
    s_manual = true;
    ESP_LOGI(TAG, "Clock set manually");
    return true;
}

int time_mgr_minutes_now(void)
{
    if (!time_mgr_valid()) {
        return -1;
    }
    const time_t now = time(NULL);
    struct tm tm_now;
    localtime_r(&now, &tm_now);
    return tm_now.tm_hour * 60 + tm_now.tm_min;
}

const char *time_mgr_status(void)
{
    if (s_synced) {
        return "NTP";
    }
    if (s_manual && time_mgr_valid()) {
        return "MANUAL";
    }
    return "CLOCK NOT SYNCED";
}
