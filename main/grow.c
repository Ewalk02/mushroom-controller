#include "grow.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "esp_log.h"
#include "esp_random.h"
#include "logger.h"
#include "settings.h"
#include "storage.h"
#include "time_mgr.h"

static const char *TAG = "grow";
static grow_session_t s_grow;

static void apply_stage_targets(void)
{
    settings_t settings = settings_get();
    if (s_grow.stage == GROW_STAGE_PINNING) {
        settings.rh_low = s_grow.profile.pin_rh_low;
        settings.rh_high = s_grow.profile.pin_rh_high;
    } else if (s_grow.stage == GROW_STAGE_RECOVERY) {
        settings.rh_low = s_grow.profile.recover_rh_low;
        settings.rh_high = s_grow.profile.recover_rh_high;
    } else {
        settings.rh_low = s_grow.profile.fruit_rh_low;
        settings.rh_high = s_grow.profile.fruit_rh_high;
    }
    settings.intake_on_s = s_grow.profile.intake_on_s;
    settings.intake_every_s = s_grow.profile.intake_every_s;
    settings.circ_on_s = s_grow.profile.circ_on_s;
    settings.circ_every_s = s_grow.profile.circ_every_s;
    settings.led_brightness = s_grow.profile.led_brightness;
    int start = s_grow.profile.light_start_min;
    if (start < 0 || start >= 24 * 60) {
        start = 7 * 60;
    }
    settings.led_on_min = start;
    settings.led_off_min = (start + s_grow.profile.light_hours * 60) % (24 * 60);
    settings_save_quiet(&settings);
}

static bool persist(void)
{
    char json[512];
    snprintf(json, sizeof(json),
             "{\"id\":\"%s\",\"species\":\"%s\",\"stage\":%d,\"run\":%d,\"flush\":%d,"
             "\"harvests\":%d,\"harvest_g\":%.1f,\"start\":%lld,\"clock\":%d,"
             "\"rh_low\":%d,\"rh_high\":%d}",
             s_grow.id, s_grow.profile.id, (int)s_grow.stage, (int)s_grow.run, s_grow.flush,
             s_grow.harvests, s_grow.harvest_g, (long long)s_grow.start_epoch,
             s_grow.start_clock_valid ? 1 : 0, s_grow.profile.rh_low, s_grow.profile.rh_high);
    const bool nvs_ok = storage_nvs_set_str("grow_json", json);
    if (storage_sd_mounted()) {
        char path[80];
        snprintf(path, sizeof(path), "/sdcard/myco/grows/%s.json", s_grow.id[0] ? s_grow.id : "none");
        storage_write_atomic("/sdcard/myco/config/active_grow.json", json);
        if (s_grow.id[0]) {
            storage_write_atomic(path, json);
        }
    }
    return nvs_ok;
}

void grow_init(void)
{
    memset(&s_grow, 0, sizeof(s_grow));
    s_grow.run = GROW_IDLE;
    char json[512];
    if (!storage_nvs_get_str("grow_json", json, sizeof(json))) {
        return;
    }
    char species[16] = {0};
    int stage = 0;
    int run = 0;
    int clock_valid = 0;
    long long start_epoch = 0;
    sscanf(json, "{\"id\":\"%23[^\"]\",\"species\":\"%15[^\"]\",\"stage\":%d,\"run\":%d,\"flush\":%d,"
                 "\"harvests\":%d,\"harvest_g\":%f,\"start\":%lld,\"clock\":%d",
           s_grow.id, species, &stage, &run, &s_grow.flush, &s_grow.harvests, &s_grow.harvest_g,
           &start_epoch, &clock_valid);
    s_grow.start_epoch = start_epoch;
    s_grow.start_clock_valid = clock_valid != 0;
    const profile_t *profile = profiles_find(species);
    if (profile == NULL) {
        ESP_LOGW(TAG, "Saved grow species missing; leaving chamber idle");
        memset(&s_grow, 0, sizeof(s_grow));
        return;
    }
    s_grow.profile = *profile;
    s_grow.stage = (grow_stage_t)stage;
    s_grow.run = (grow_run_t)run;
    if (s_grow.run == GROW_ACTIVE || s_grow.run == GROW_PAUSED) {
        apply_stage_targets();
    }
    ESP_LOGI(TAG, "Restored grow %s species %s run %d", s_grow.id, s_grow.profile.name, (int)s_grow.run);
}

bool grow_start(const profile_t *profile)
{
    if (profile == NULL) {
        return false;
    }
    memset(&s_grow, 0, sizeof(s_grow));
    snprintf(s_grow.id, sizeof(s_grow.id), "g%08lx", (unsigned long)esp_random());
    s_grow.profile = *profile;
    s_grow.stage = GROW_STAGE_PINNING;
    s_grow.run = GROW_ACTIVE;
    s_grow.flush = 1;
    s_grow.start_clock_valid = time_mgr_valid();
    s_grow.start_epoch = s_grow.start_clock_valid ? time(NULL) : 0;
    apply_stage_targets();
    ESP_LOGI(TAG, "Started grow %s from snapshot of %s", s_grow.id, profile->name);
    const bool ok = persist();
    logger_session_begin(s_grow.id, &s_grow.profile);
    return ok;
}

bool grow_pause(void)
{
    if (s_grow.run != GROW_ACTIVE) {
        return false;
    }
    s_grow.run = GROW_PAUSED;
    return persist();
}

bool grow_resume(void)
{
    if (s_grow.run != GROW_PAUSED) {
        return false;
    }
    s_grow.run = GROW_ACTIVE;
    return persist();
}

bool grow_stop(void)
{
    logger_session_end();
    s_grow.run = GROW_IDLE;
    return persist();
}

bool grow_set_stage(grow_stage_t stage)
{
    if (s_grow.run == GROW_IDLE) {
        return false;
    }
    s_grow.stage = stage;
    apply_stage_targets();
    logger_session_stage(grow_stage_name(stage));
    return persist();
}

bool grow_add_harvest(float grams)
{
    if (grams < 0.0f) {
        return false;
    }
    s_grow.harvests++;
    s_grow.harvest_g += grams;
    s_grow.stage = GROW_STAGE_RECOVERY;
    apply_stage_targets();
    logger_session_stage("RECOVERY");
    return persist();
}

bool grow_next_flush(void)
{
    if (s_grow.run == GROW_IDLE) {
        return false;
    }
    s_grow.flush++;
    s_grow.stage = GROW_STAGE_PINNING;
    s_grow.run = GROW_ACTIVE;
    apply_stage_targets();
    logger_session_stage("PINNING");
    return persist();
}

bool grow_save_as_custom(void)
{
    return profiles_save_custom(&s_grow.profile);
}

bool grow_apply_profile(const profile_t *profile)
{
    if (profile == NULL || s_grow.run == GROW_IDLE) {
        return false;
    }
    if (strcmp(s_grow.profile.id, profile->id) != 0) {
        return false;
    }
    const profile_t before = s_grow.profile;
    s_grow.profile = *profile;
    apply_stage_targets();
    logger_log_profile_change(&before, &s_grow.profile);
    return persist();
}

bool grow_flush(void)
{
    return persist();
}

grow_session_t grow_get(void)
{
    return s_grow;
}

const char *grow_stage_name(grow_stage_t stage)
{
    switch (stage) {
    case GROW_STAGE_PINNING:
        return "PINNING";
    case GROW_STAGE_FRUITING:
        return "FRUITING";
    case GROW_STAGE_RECOVERY:
        return "RECOVERY";
    default:
        return "NONE";
    }
}

bool grow_is_controlling(void)
{
    return s_grow.run == GROW_ACTIVE;
}
