#include "crash_log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "esp_core_dump.h"
#include "esp_log.h"
#include "esp_system.h"
#include "fw_version.h"
#include "storage.h"

static const char *TAG = "crash";

typedef struct {
    int number;
    char time[24];
    char reason[24];
    char task[16];
    char pc[16];
    char firmware[16];
    char backtrace[192];
    bool time_pending;
    bool saved_sd;
} crash_record_t;

static crash_record_t s_records[CRASH_LOG_MAX];
static int s_count;
static int s_next_number = 1;
static bool s_captured;

static const char *reason_name(esp_reset_reason_t reason)
{
    switch (reason) {
    case ESP_RST_PANIC: return "panic";
    case ESP_RST_INT_WDT: return "interrupt watchdog";
    case ESP_RST_TASK_WDT: return "task watchdog";
    case ESP_RST_WDT: return "watchdog";
    case ESP_RST_BROWNOUT: return "brownout";
    case ESP_RST_PWR_GLITCH: return "power glitch";
    case ESP_RST_CPU_LOCKUP: return "cpu lockup";
    case ESP_RST_UNKNOWN: return "unknown";
    default: return NULL;
    }
}

static bool year_ok(time_t now)
{
    struct tm tm_now;
    localtime_r(&now, &tm_now);
    return (tm_now.tm_year + 1900) >= 2024;
}

static bool format_now(char *out, size_t len)
{
    const time_t now = time(NULL);
    if (!year_ok(now)) {
        return false;
    }
    struct tm tm_now;
    localtime_r(&now, &tm_now);
    strftime(out, len, "%Y-%m-%d %H:%M", &tm_now);
    return true;
}

static bool format_saved_clock(char *out, size_t len)
{
    char stamp[32];
    if (!storage_nvs_get_str("clock_meta", stamp, sizeof(stamp))) {
        return false;
    }
    const time_t saved = (time_t)atoll(stamp);
    if (!year_ok(saved)) {
        return false;
    }
    struct tm tm_saved;
    localtime_r(&saved, &tm_saved);
    strftime(out, len, "%Y-%m-%d %H:%M", &tm_saved);
    return true;
}

static void nvs_key(int slot, char *out, size_t len)
{
    snprintf(out, len, "crash_%02d", slot);
}

static void record_to_json(const crash_record_t *rec, char *out, size_t len)
{
    snprintf(out, len,
             "{\"n\":%d,\"t\":\"%s\",\"r\":\"%s\",\"task\":\"%s\",\"pc\":\"%s\","
             "\"fw\":\"%s\",\"bt\":\"%s\",\"pending\":%d,\"sd\":%d}",
             rec->number, rec->time, rec->reason, rec->task, rec->pc, rec->firmware,
             rec->backtrace, rec->time_pending ? 1 : 0, rec->saved_sd ? 1 : 0);
}

static bool json_str(const char *json, const char *key, char *out, size_t out_len)
{
    char pattern[20];
    snprintf(pattern, sizeof(pattern), "\"%s\":\"", key);
    const char *start = strstr(json, pattern);
    if (start == NULL) {
        return false;
    }
    start += strlen(pattern);
    const char *end = strchr(start, '"');
    if (end == NULL) {
        return false;
    }
    size_t n = (size_t)(end - start);
    if (n >= out_len) {
        n = out_len - 1;
    }
    memcpy(out, start, n);
    out[n] = '\0';
    return true;
}

static int json_int(const char *json, const char *key, int fallback)
{
    char pattern[20];
    snprintf(pattern, sizeof(pattern), "\"%s\":", key);
    const char *start = strstr(json, pattern);
    if (start == NULL) {
        return fallback;
    }
    return atoi(start + strlen(pattern));
}

static bool json_to_record(const char *json, crash_record_t *rec)
{
    memset(rec, 0, sizeof(*rec));
    rec->number = json_int(json, "n", 0);
    if (rec->number <= 0) {
        return false;
    }
    json_str(json, "t", rec->time, sizeof(rec->time));
    json_str(json, "r", rec->reason, sizeof(rec->reason));
    json_str(json, "task", rec->task, sizeof(rec->task));
    json_str(json, "pc", rec->pc, sizeof(rec->pc));
    json_str(json, "fw", rec->firmware, sizeof(rec->firmware));
    json_str(json, "bt", rec->backtrace, sizeof(rec->backtrace));
    rec->time_pending = json_int(json, "pending", 0) != 0;
    rec->saved_sd = json_int(json, "sd", 0) != 0;
    return rec->time[0] != '\0' && rec->reason[0] != '\0';
}

static void persist_index(void)
{
    storage_nvs_set_i32("crash_n", s_count);
    storage_nvs_set_i32("crash_next", s_next_number);
}

static void persist_slot(int slot)
{
    char key[16];
    char json[384];
    nvs_key(slot, key, sizeof(key));
    record_to_json(&s_records[slot], json, sizeof(json));
    storage_nvs_set_str(key, json);
}

static void load_records(void)
{
    int32_t count = 0;
    int32_t next = 1;
    storage_nvs_get_i32("crash_n", &count);
    storage_nvs_get_i32("crash_next", &next);
    if (count < 0) {
        count = 0;
    }
    if (count > CRASH_LOG_MAX) {
        count = CRASH_LOG_MAX;
    }
    s_count = 0;
    for (int i = 0; i < count; i++) {
        char key[16];
        char json[384];
        nvs_key(i, key, sizeof(key));
        if (storage_nvs_get_str(key, json, sizeof(json)) && json_to_record(json, &s_records[s_count])) {
            s_count++;
        }
    }
    s_next_number = next > 0 ? (int)next : (s_count + 1);
}

static void fill_backtrace(crash_record_t *rec)
{
    rec->task[0] = '\0';
    rec->pc[0] = '\0';
    rec->backtrace[0] = '\0';
#if CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH
    if (esp_core_dump_image_check() != ESP_OK) {
        return;
    }
    char panic_reason[160];
    if (esp_core_dump_get_panic_reason(panic_reason, sizeof(panic_reason)) == ESP_OK && panic_reason[0]) {
        ESP_LOGW(TAG, "Core dump panic: %s", panic_reason);
    }
    esp_core_dump_summary_t summary;
    memset(&summary, 0, sizeof(summary));
    if (esp_core_dump_get_summary(&summary) != ESP_OK) {
        return;
    }
    strncpy(rec->task, summary.exc_task, sizeof(rec->task) - 1);
    snprintf(rec->pc, sizeof(rec->pc), "0x%08lx", (unsigned long)summary.exc_pc);
    snprintf(rec->backtrace, sizeof(rec->backtrace),
             "mcause=0x%08lx mtval=0x%08lx ra=0x%08lx sp=0x%08lx stack=%lu",
             (unsigned long)summary.ex_info.mcause,
             (unsigned long)summary.ex_info.mtval,
             (unsigned long)summary.ex_info.ra,
             (unsigned long)summary.ex_info.sp,
             (unsigned long)summary.exc_bt_info.dump_size);
#else
    (void)rec;
#endif
}

static bool write_sd_record(crash_record_t *rec)
{
    if (!storage_sd_mounted()) {
        return false;
    }
    mkdir("/sdcard/myco/logs/crashes", 0775);

    char path[80];
    snprintf(path, sizeof(path), "/sdcard/myco/logs/crashes/crash_%04d.txt", rec->number);
    char body[640];
    snprintf(body, sizeof(body),
             "crash=%d\ntime=%s\nreason=%s\nfirmware=%s\ntask=%s\npc=%s\nbacktrace=%s\n",
             rec->number, rec->time, rec->reason, rec->firmware,
             rec->task[0] ? rec->task : "unknown",
             rec->pc[0] ? rec->pc : "unknown",
             rec->backtrace[0] ? rec->backtrace : "none");
    if (!storage_write_atomic(path, body)) {
        return false;
    }

    char line[192];
    snprintf(line, sizeof(line), "%d,%s,%s,%s,%s,%s",
             rec->number, rec->time, rec->reason, rec->firmware,
             rec->task[0] ? rec->task : "unknown",
             rec->pc[0] ? rec->pc : "unknown");
    storage_append_line("/sdcard/myco/logs/crashes/crashes.csv", line);
    rec->saved_sd = true;
    return true;
}

static void sync_sd(void)
{
    if (!storage_sd_mounted()) {
        return;
    }
    for (int i = 0; i < s_count; i++) {
        if (!s_records[i].saved_sd && write_sd_record(&s_records[i])) {
            persist_slot(i);
        } else if (s_records[i].saved_sd && !s_records[i].time_pending) {
            /* Keep the SD text file aligned if the clock was filled in later. */
            char path[80];
            snprintf(path, sizeof(path), "/sdcard/myco/logs/crashes/crash_%04d.txt", s_records[i].number);
            char existing[640];
            if (storage_read_text(path, existing, sizeof(existing)) &&
                strstr(existing, "CLOCK NOT SYNCED") != NULL) {
                s_records[i].saved_sd = false;
                if (write_sd_record(&s_records[i])) {
                    persist_slot(i);
                }
            }
        }
    }
}

static void stamp_pending(void)
{
    char stamp[24];
    if (!format_now(stamp, sizeof(stamp))) {
        return;
    }
    for (int i = 0; i < s_count; i++) {
        if (!s_records[i].time_pending) {
            continue;
        }
        strncpy(s_records[i].time, stamp, sizeof(s_records[i].time) - 1);
        s_records[i].time_pending = false;
        s_records[i].saved_sd = false;
        persist_slot(i);
        ESP_LOGI(TAG, "Crash %d time set to %s", s_records[i].number, s_records[i].time);
    }
}

void crash_log_capture(void)
{
    if (s_captured) {
        return;
    }
    s_captured = true;
    load_records();

    const esp_reset_reason_t reason = esp_reset_reason();
    const char *name = reason_name(reason);
    ESP_LOGI(TAG, "Reset reason: %s (%d)", name ? name : "normal", (int)reason);
    if (name == NULL) {
#if CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH
        if (esp_core_dump_image_check() == ESP_OK) {
            esp_core_dump_image_erase();
        }
#endif
        return;
    }

    crash_record_t rec;
    memset(&rec, 0, sizeof(rec));
    rec.number = s_next_number++;
    strncpy(rec.reason, name, sizeof(rec.reason) - 1);
    strncpy(rec.firmware, FW_VERSION, sizeof(rec.firmware) - 1);
    if (format_now(rec.time, sizeof(rec.time)) || format_saved_clock(rec.time, sizeof(rec.time))) {
        rec.time_pending = false;
    } else {
        strncpy(rec.time, "CLOCK NOT SYNCED", sizeof(rec.time) - 1);
        rec.time_pending = true;
    }
    fill_backtrace(&rec);

    if (s_count == CRASH_LOG_MAX) {
        memmove(&s_records[0], &s_records[1], sizeof(s_records[0]) * (CRASH_LOG_MAX - 1));
        s_count--;
    }
    s_records[s_count] = rec;
    persist_slot(s_count);
    s_count++;
    persist_index();

    ESP_LOGW(TAG, "Crash %d recorded: %s at %s task %s pc %s",
             rec.number, rec.reason, rec.time,
             rec.task[0] ? rec.task : "unknown",
             rec.pc[0] ? rec.pc : "unknown");

#if CONFIG_ESP_COREDUMP_ENABLE_TO_FLASH
    if (esp_core_dump_image_check() == ESP_OK) {
        esp_core_dump_image_erase();
    }
#endif
}

void crash_log_poll(void)
{
    stamp_pending();
    sync_sd();
}

int crash_log_count(void)
{
    return s_count;
}

bool crash_log_get(int newest_index, crash_log_item_t *out)
{
    if (out == NULL || newest_index < 0 || newest_index >= s_count) {
        return false;
    }
    const crash_record_t *rec = &s_records[s_count - 1 - newest_index];
    out->number = rec->number;
    strncpy(out->time, rec->time, sizeof(out->time) - 1);
    out->time[sizeof(out->time) - 1] = '\0';
    strncpy(out->reason, rec->reason, sizeof(out->reason) - 1);
    out->reason[sizeof(out->reason) - 1] = '\0';
    return true;
}
