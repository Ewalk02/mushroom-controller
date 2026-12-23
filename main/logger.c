#include "logger.h"

#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "control.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "grow.h"
#include "outputs.h"
#include "sensors.h"
#include "storage.h"
#include "time_mgr.h"

static const char *TAG = "logger";
static SemaphoreHandle_t s_lock;
static char s_active_id[24];
static void write_sample(void);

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

static void stamp_now(char *out, size_t len)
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

static void session_dir(const char *id, char *out, size_t len)
{
    snprintf(out, len, "/sdcard/myco/logs/sessions/%s", id);
}

static void session_file(const char *id, const char *name, char *out, size_t len)
{
    snprintf(out, len, "/sdcard/myco/logs/sessions/%s/%s", id, name);
}

static bool mkdir_if_needed(const char *path)
{
    struct stat st;
    if (stat(path, &st) == 0) {
        return S_ISDIR(st.st_mode);
    }
    return mkdir(path, 0775) == 0;
}

static void json_escape(const char *in, char *out, size_t len)
{
    size_t n = 0;
    if (in == NULL || len == 0) {
        return;
    }
    for (; *in && n + 2 < len; in++) {
        if (*in == '"' || *in == '\\') {
            out[n++] = ' ';
        } else if (*in == '\n') {
            out[n++] = ' ';
        } else {
            out[n++] = *in;
        }
    }
    out[n] = '\0';
}

static void profile_json(const profile_t *p, char *out, size_t len)
{
    char name[24];
    char notes[80];
    json_escape(p->name, name, sizeof(name));
    json_escape(p->notes, notes, sizeof(notes));
    snprintf(out, len,
             "{\"id\":\"%s\",\"name\":\"%s\",\"temp_low_f\":%d,\"temp_high_f\":%d,"
             "\"rh_low\":%d,\"rh_high\":%d,\"light_hours\":%d,\"light_start_min\":%d,\"led_brightness\":%d,"
             "\"intake_on_s\":%d,\"intake_every_s\":%d,\"circ_on_s\":%d,\"circ_every_s\":%d,"
             "\"pin_rh_low\":%d,\"pin_rh_high\":%d,\"fruit_rh_low\":%d,\"fruit_rh_high\":%d,"
             "\"recover_rh_low\":%d,\"recover_rh_high\":%d,\"pin_days\":%d,\"fruit_days\":%d,"
             "\"notes\":\"%s\"}",
             p->id, name, p->temp_low_f, p->temp_high_f, p->rh_low, p->rh_high, p->light_hours,
             p->light_start_min, p->led_brightness, p->intake_on_s, p->intake_every_s, p->circ_on_s,
             p->circ_every_s,
             p->pin_rh_low, p->pin_rh_high, p->fruit_rh_low, p->fruit_rh_high, p->recover_rh_low,
             p->recover_rh_high, p->pin_days, p->fruit_days, notes);
}

static bool write_session_meta(const char *id, const char *name, const char *species,
                               const char *start, const char *end, const char *pinning,
                               const char *fruiting, const char *recovery, const char *stage,
                               const profile_t *profile)
{
    char path[96];
    char profile_body[900];
    char body[1800];
    session_file(id, "session.json", path, sizeof(path));
    profile_json(profile, profile_body, sizeof(profile_body));
    snprintf(body, sizeof(body),
             "{\"id\":\"%s\",\"name\":\"%s\",\"species\":\"%s\",\"start\":\"%s\",\"end\":\"%s\","
             "\"pinning\":\"%s\",\"fruiting\":\"%s\",\"recovery\":\"%s\",\"stage\":\"%s\","
             "\"profile\":%s}",
             id, name, species, start, end, pinning, fruiting, recovery, stage, profile_body);
    return storage_write_atomic(path, body);
}

static bool read_raw(const char *path, char *out, size_t out_len)
{
    if (storage_read_text(path, out, out_len)) {
        return true;
    }
    FILE *f = fopen(path, "r");
    if (f == NULL) {
        return false;
    }
    const size_t n = fread(out, 1, out_len - 1, f);
    fclose(f);
    out[n] = '\0';
    return n > 0;
}

static void json_str(const char *json, const char *key, char *out, size_t len)
{
    char pattern[32];
    snprintf(pattern, sizeof(pattern), "\"%s\":\"", key);
    const char *p = strstr(json, pattern);
    if (p == NULL || len == 0) {
        if (len) {
            out[0] = '\0';
        }
        return;
    }
    p += strlen(pattern);
    size_t i = 0;
    while (*p && *p != '"' && i + 1 < len) {
        out[i++] = *p++;
    }
    out[i] = '\0';
}

static bool load_session_info(const char *id, logger_session_info_t *out)
{
    char path[96];
    char json[1800];
    session_file(id, "session.json", path, sizeof(path));
    if (!read_raw(path, json, sizeof(json))) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    strncpy(out->id, id, sizeof(out->id) - 1);
    json_str(json, "name", out->name, sizeof(out->name));
    json_str(json, "species", out->species, sizeof(out->species));
    json_str(json, "start", out->start, sizeof(out->start));
    json_str(json, "end", out->end, sizeof(out->end));
    json_str(json, "pinning", out->pinning, sizeof(out->pinning));
    json_str(json, "fruiting", out->fruiting, sizeof(out->fruiting));
    json_str(json, "recovery", out->recovery, sizeof(out->recovery));
    json_str(json, "stage", out->stage, sizeof(out->stage));
    out->active = out->end[0] == '\0';
    return out->name[0] != '\0' || out->species[0] != '\0';
}

static bool append_file(const char *path, const char *line)
{
    FILE *f = fopen(path, "a");
    if (f == NULL) {
        return false;
    }
    fputs(line, f);
    fputc('\n', f);
    fflush(f);
    fclose(f);
    return true;
}

static bool copy_file(const char *src, const char *dst)
{
    FILE *in = fopen(src, "rb");
    if (in == NULL) {
        return false;
    }
    FILE *out = fopen(dst, "wb");
    if (out == NULL) {
        fclose(in);
        return false;
    }
    char buf[512];
    size_t n;
    bool ok = true;
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0) {
        if (fwrite(buf, 1, n, out) != n) {
            ok = false;
            break;
        }
    }
    fclose(in);
    fclose(out);
    return ok;
}

static bool join_path(char *out, size_t out_len, const char *dir, const char *name)
{
    const int n = snprintf(out, out_len, "%s/%s", dir, name);
    return n > 0 && (size_t)n < out_len;
}

static bool copy_tree(const char *src, const char *dst)
{
    if (!mkdir_if_needed(dst)) {
        return false;
    }
    DIR *dir = opendir(src);
    if (dir == NULL) {
        return false;
    }
    bool ok = true;
    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        char from[320];
        char to[320];
        if (!join_path(from, sizeof(from), src, ent->d_name) ||
            !join_path(to, sizeof(to), dst, ent->d_name)) {
            ok = false;
            continue;
        }
        struct stat st;
        if (stat(from, &st) != 0) {
            ok = false;
            continue;
        }
        if (S_ISDIR(st.st_mode)) {
            if (!copy_tree(from, to)) {
                ok = false;
            }
        } else if (!copy_file(from, to)) {
            ok = false;
        }
    }
    closedir(dir);
    return ok;
}

static void log_change_line(const char *field, const char *before, const char *after)
{
    if (s_active_id[0] == '\0' || !storage_sd_mounted()) {
        return;
    }
    char path[96];
    char stamp[24];
    char line[160];
    session_file(s_active_id, "changes.csv", path, sizeof(path));
    stamp_now(stamp, sizeof(stamp));
    snprintf(line, sizeof(line), "%s,%s,%s,%s", stamp, field, before, after);
    append_file(path, line);
}

static void log_change_int(const char *field, int before, int after)
{
    if (before == after) {
        return;
    }
    char a[16];
    char b[16];
    snprintf(a, sizeof(a), "%d", before);
    snprintf(b, sizeof(b), "%d", after);
    log_change_line(field, a, b);
}

void logger_session_begin(const char *id, const profile_t *profile)
{
    if (id == NULL || profile == NULL || !storage_sd_mounted()) {
        return;
    }
    lock();
    mkdir_if_needed("/sdcard/myco/logs/sessions");
    char dir[80];
    session_dir(id, dir, sizeof(dir));
    mkdir_if_needed(dir);

    char start[24];
    stamp_now(start, sizeof(start));
    write_session_meta(id, profile->name, profile->id, start, "", start, "", "", "PINNING", profile);

    char path[96];
    session_file(id, "samples.csv", path, sizeof(path));
    FILE *samples = fopen(path, "w");
    if (samples) {
        fputs("timestamp,temp_f,humidity_rh,light_pct,stage\n", samples);
        fclose(samples);
    }
    session_file(id, "changes.csv", path, sizeof(path));
    FILE *changes = fopen(path, "w");
    if (changes) {
        fputs("timestamp,field,from,to\n", changes);
        fclose(changes);
    }
    session_file(id, "profile_initial.json", path, sizeof(path));
    char profile_body[900];
    profile_json(profile, profile_body, sizeof(profile_body));
    storage_write_atomic(path, profile_body);

    strncpy(s_active_id, id, sizeof(s_active_id) - 1);
    unlock();
    ESP_LOGI(TAG, "Started session log %s", id);
    write_sample();
}

void logger_session_stage(const char *stage_name)
{
    if (stage_name == NULL) {
        return;
    }
    lock();
    if (s_active_id[0] == '\0') {
        unlock();
        return;
    }
    logger_session_info_t info;
    if (!load_session_info(s_active_id, &info)) {
        unlock();
        return;
    }
    char now[24];
    stamp_now(now, sizeof(now));
    const grow_session_t grow = grow_get();
    if (strcmp(stage_name, "PINNING") == 0 && info.pinning[0] == '\0') {
        strncpy(info.pinning, now, sizeof(info.pinning) - 1);
    } else if (strcmp(stage_name, "FRUITING") == 0) {
        strncpy(info.fruiting, now, sizeof(info.fruiting) - 1);
    } else if (strcmp(stage_name, "RECOVERY") == 0) {
        strncpy(info.recovery, now, sizeof(info.recovery) - 1);
    }
    write_session_meta(s_active_id, info.name, info.species, info.start, info.end, info.pinning,
                       info.fruiting, info.recovery, stage_name, &grow.profile);
    char before[16];
    strncpy(before, info.stage[0] ? info.stage : "NONE", sizeof(before) - 1);
    log_change_line("stage", before, stage_name);
    unlock();
}

void logger_session_end(void)
{
    lock();
    if (s_active_id[0] == '\0') {
        unlock();
        return;
    }
    logger_session_info_t info;
    if (load_session_info(s_active_id, &info)) {
        char now[24];
        stamp_now(now, sizeof(now));
        const grow_session_t grow = grow_get();
        write_session_meta(s_active_id, info.name, info.species, info.start, now, info.pinning,
                           info.fruiting, info.recovery, grow_stage_name(grow.stage), &grow.profile);
    }
    ESP_LOGI(TAG, "Closed session log %s", s_active_id);
    s_active_id[0] = '\0';
    unlock();
}

void logger_session_resume(void)
{
    const grow_session_t grow = grow_get();
    if (grow.run == GROW_IDLE || grow.id[0] == '\0' || !storage_sd_mounted()) {
        return;
    }
    logger_session_info_t info;
    if (load_session_info(grow.id, &info) && info.end[0] == '\0') {
        lock();
        strncpy(s_active_id, grow.id, sizeof(s_active_id) - 1);
        unlock();
        ESP_LOGI(TAG, "Resumed session log %s", grow.id);
        return;
    }
    logger_session_begin(grow.id, &grow.profile);
}

void logger_log_profile_change(const profile_t *before, const profile_t *after)
{
    if (before == NULL || after == NULL) {
        return;
    }
    lock();
    log_change_int("temp_low_f", before->temp_low_f, after->temp_low_f);
    log_change_int("temp_high_f", before->temp_high_f, after->temp_high_f);
    log_change_int("rh_low", before->rh_low, after->rh_low);
    log_change_int("rh_high", before->rh_high, after->rh_high);
    log_change_int("light_hours", before->light_hours, after->light_hours);
    log_change_int("light_start_min", before->light_start_min, after->light_start_min);
    log_change_int("led_brightness", before->led_brightness, after->led_brightness);
    log_change_int("intake_on_s", before->intake_on_s, after->intake_on_s);
    log_change_int("intake_every_s", before->intake_every_s, after->intake_every_s);
    log_change_int("circ_on_s", before->circ_on_s, after->circ_on_s);
    log_change_int("circ_every_s", before->circ_every_s, after->circ_every_s);
    log_change_int("pin_rh_low", before->pin_rh_low, after->pin_rh_low);
    log_change_int("pin_rh_high", before->pin_rh_high, after->pin_rh_high);
    log_change_int("fruit_rh_low", before->fruit_rh_low, after->fruit_rh_low);
    log_change_int("fruit_rh_high", before->fruit_rh_high, after->fruit_rh_high);
    log_change_int("recover_rh_low", before->recover_rh_low, after->recover_rh_low);
    log_change_int("recover_rh_high", before->recover_rh_high, after->recover_rh_high);
    log_change_int("pin_days", before->pin_days, after->pin_days);
    log_change_int("fruit_days", before->fruit_days, after->fruit_days);
    if (strcmp(before->name, after->name) != 0) {
        log_change_line("name", before->name, after->name);
    }
    unlock();
}

void logger_log_settings_change(const settings_t *before, const settings_t *after)
{
    if (before == NULL || after == NULL) {
        return;
    }
    lock();
    log_change_int("rh_low", before->rh_low, after->rh_low);
    log_change_int("rh_high", before->rh_high, after->rh_high);
    log_change_int("rh_cutoff", before->rh_cutoff, after->rh_cutoff);
    log_change_int("mist_max_s", before->mist_max_s, after->mist_max_s);
    log_change_int("mist_min_off_s", before->mist_min_off_s, after->mist_min_off_s);
    log_change_int("mist_purge_s", before->mist_purge_s, after->mist_purge_s);
    log_change_int("intake_on_s", before->intake_on_s, after->intake_on_s);
    log_change_int("intake_every_s", before->intake_every_s, after->intake_every_s);
    log_change_int("circ_on_s", before->circ_on_s, after->circ_on_s);
    log_change_int("circ_every_s", before->circ_every_s, after->circ_every_s);
    log_change_int("led_on_min", before->led_on_min, after->led_on_min);
    log_change_int("led_off_min", before->led_off_min, after->led_off_min);
    log_change_int("led_brightness", before->led_brightness, after->led_brightness);
    unlock();
}

int logger_list_sessions(logger_session_info_t *out, int max_count)
{
    if (out == NULL || max_count <= 0 || !storage_sd_mounted()) {
        return 0;
    }
    DIR *dir = opendir("/sdcard/myco/logs/sessions");
    if (dir == NULL) {
        return 0;
    }
    int count = 0;
    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL && count < max_count) {
        if (ent->d_name[0] == '.') {
            continue;
        }
        if (load_session_info(ent->d_name, &out[count])) {
            count++;
        }
    }
    closedir(dir);
    return count;
}

bool logger_read_session(const char *id, logger_session_info_t *out)
{
    return id && out && load_session_info(id, out);
}

bool logger_dump_session(const char *id, char *dest_out, size_t dest_len)
{
    if (id == NULL || !storage_sd_mounted()) {
        return false;
    }
    char src[80];
    char dst[96];
    session_dir(id, src, sizeof(src));
    snprintf(dst, sizeof(dst), "/sdcard/myco/exports/session_%s", id);
    mkdir_if_needed("/sdcard/myco/exports");
    const bool ok = copy_tree(src, dst);
    if (dest_out && dest_len) {
        snprintf(dest_out, dest_len, "%s", dst);
    }
    return ok;
}

bool logger_dump_all(char *dest_out, size_t dest_len)
{
    if (!storage_sd_mounted()) {
        return false;
    }
    char stamp[24];
    stamp_now(stamp, sizeof(stamp));
    for (char *p = stamp; *p; p++) {
        if (*p == ' ' || *p == ':') {
            *p = '-';
        }
    }
    char dst[96];
    snprintf(dst, sizeof(dst), "/sdcard/myco/exports/full_%s", stamp);
    mkdir_if_needed("/sdcard/myco/exports");
    const bool ok = copy_tree("/sdcard/myco/logs", dst);
    if (dest_out && dest_len) {
        snprintf(dest_out, dest_len, "%s", dst);
    }
    return ok;
}

static void write_sample(void)
{
    if (!storage_sd_mounted()) {
        return;
    }
    const grow_session_t grow = grow_get();
    lock();
    const bool session_open = s_active_id[0] != '\0' && grow.run != GROW_IDLE;
    char id[24];
    strncpy(id, s_active_id, sizeof(id) - 1);
    id[sizeof(id) - 1] = '\0';
    unlock();

    sensor_reading_t sensors;
    sensors_get(&sensors);
    char stamp[24];
    stamp_now(stamp, sizeof(stamp));
    char line[160];
    snprintf(line, sizeof(line), "%s,%.1f,%.1f,%d,%s",
             stamp,
             sensors.sht_valid ? sensors_c_to_f(sensors.temperature_c) : -1.0f,
             sensors.sht_valid ? sensors.humidity_rh : -1.0f,
             sensors.light_present ? sensors.light_percent : -1,
             grow.run == GROW_IDLE ? "IDLE" : grow_stage_name(grow.stage));

    if (session_open) {
        char path[96];
        session_file(id, "samples.csv", path, sizeof(path));
        if (!append_file(path, line)) {
            ESP_LOGW(TAG, "Session sample write failed");
        }
    }

    /* Keep a chamber-wide minute log for full-card dumps. */
    storage_append_line("/sdcard/myco/logs/environment/today.csv", line);
}

static void logger_task(void *arg)
{
    (void)arg;
    logger_session_resume();
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(60000));
        write_sample();
    }
}

void logger_start(void)
{
    s_lock = xSemaphoreCreateMutex();
    mkdir_if_needed("/sdcard/myco/logs/sessions");
    xTaskCreate(logger_task, "logger", 6144, NULL, 3, NULL);
}

bool logger_export_csv(void)
{
    char dest[96];
    return logger_dump_all(dest, sizeof(dest));
}
