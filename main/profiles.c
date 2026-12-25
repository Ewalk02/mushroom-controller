#include "profiles.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "esp_attr.h"
#include "esp_log.h"
#include "grow.h"
#include "storage.h"

static const char *TAG = "profiles";
static EXT_RAM_BSS_ATTR profile_t s_profiles[PROFILE_MAX];
static int s_count;
static void profiles_backup_clear_id(const char *id);

static void fill(profile_t *p, const char *id, const char *name, const char *sci,
                 const char *category, const char *notes,
                 int t0, int t1, int rh0, int rh1, int light_h,
                 int in_on, int in_every, int circ_on, int circ_every)
{
    memset(p, 0, sizeof(*p));
    strncpy(p->id, id, sizeof(p->id) - 1);
    strncpy(p->name, name, sizeof(p->name) - 1);
    strncpy(p->scientific, sci, sizeof(p->scientific) - 1);
    strncpy(p->category, category, sizeof(p->category) - 1);
    strncpy(p->notes, notes, sizeof(p->notes) - 1);
    p->temp_low_f = t0;
    p->temp_high_f = t1;
    p->rh_low = rh0;
    p->rh_high = rh1;
    p->light_hours = light_h;
    p->light_start_min = 7 * 60;
    p->led_brightness = 80;
    p->intake_on_s = in_on;
    p->intake_every_s = in_every;
    p->circ_on_s = circ_on;
    p->circ_every_s = circ_every;
    p->pin_rh_low = rh0 + 1;
    p->pin_rh_high = rh1;
    p->fruit_rh_low = rh0;
    p->fruit_rh_high = rh1;
    p->recover_rh_low = rh0 > 4 ? rh0 - 4 : 0;
    p->recover_rh_high = rh1 > 3 ? rh1 - 3 : rh1;
    p->pin_days = 5;
    p->fruit_days = 7;
}

static void load_factory_one(int index, profile_t *out)
{
    const char *standard = "Adjustable starting preset, not a guaranteed optimum.";
    const char *shared = "Prefers cool-to-mild fruiting temps, moderate fresh air, and consistent moisture.";

    switch (index) {
    case 0:
        fill(out, "blue_oyster", "Blue Oyster", "Pleurotus ostreatus",
             "Gourmet", standard, 55, 65, 88, 93, 12, 45, 1800, 30, 300);
        break;
    case 1:
        fill(out, "pink_oyster", "Pink Oyster", "Pleurotus djamor",
             "Gourmet", standard, 70, 85, 88, 93, 12, 45, 1800, 30, 300);
        break;
    case 2:
        fill(out, "lions_mane", "Lion's Mane", "Hericium erinaceus",
             "Gourmet", standard, 60, 68, 88, 93, 12, 45, 1800, 30, 300);
        break;
    case 3:
        fill(out, "shiitake", "Shiitake", "Lentinula edodes",
             "Gourmet", standard, 60, 70, 85, 90, 12, 30, 1800, 30, 300);
        break;
    case 4:
        fill(out, "chestnut", "Chestnut", "Pholiota adiposa",
             "Gourmet", standard, 60, 70, 88, 93, 12, 30, 1800, 30, 300);
        break;
    case 5:
        fill(out, "king_oyster", "King Oyster", "Pleurotus eryngii",
             "Gourmet", standard, 50, 65, 85, 90, 12, 30, 1800, 20, 300);
        break;
    case 6:
        fill(out, "turkey_tail", "Turkey Tail", "Trametes versicolor",
             "Medicinal", standard, 55, 70, 88, 93, 12, 30, 1800, 30, 300);
        break;
    case 7:
        fill(out, "reishi", "Reishi Conk", "Ganoderma lucidum",
             "Medicinal", standard, 75, 85, 88, 93, 12, 30, 1800, 20, 300);
        break;
    case 8:
        fill(out, "pioppino", "Pioppino", "Cyclocybe aegerita",
             "Gourmet", standard, 60, 70, 88, 92, 12, 45, 1800, 30, 300);
        break;
    case 9:
        fill(out, "enoki", "Enoki", "Flammulina velutipes",
             "Gourmet", standard, 45, 60, 88, 93, 10, 30, 1800, 20, 300);
        break;
    case 10:
        fill(out, "cordyceps", "Cordyceps", "Cordyceps militaris",
             "Medicinal",
             "Prefers cool-to-mild fruiting temps, moderate fresh air, and consistent moisture. Harvest when clubs are bright orange and firm.",
             60, 70, 85, 92, 12, 30, 1800, 20, 300);
        break;
    case 11:
        fill(out, "psilocybin", "Psilocybin", "Psilocybe cubensis",
             "Specialty", shared, 60, 70, 85, 92, 12, 30, 1800, 20, 300);
        break;
    case 12:
        fill(out, "golden_oyster", "Golden Oyster", "Pleurotus citrinopileatus",
             "Gourmet",
             "Warm-loving oyster; high fresh-air demand. Monitor cap shape and avoid wet surfaces.",
             70, 80, 90, 95, 12, 45, 1800, 30, 300);
        break;
    case 13:
        fill(out, "phoenix", "Phoenix Oyster", "Pleurotus pulmonarius",
             "Gourmet",
             "Warm-weather oyster; frequent fresh air helps prevent elongated stems and small caps.",
             65, 75, 85, 90, 12, 45, 1800, 30, 300);
        break;
    case 14:
        fill(out, "elm_oyster", "Elm Oyster", "Hypsizygus ulmarius",
             "Gourmet",
             "Hardwood decomposer; oyster-like common name, but not a Pleurotus species.",
             60, 75, 90, 95, 12, 45, 1800, 30, 300);
        break;
    case 15:
        fill(out, "maitake", "Maitake", "Grifola frondosa",
             "Medicinal",
             "Advanced hardwood species; pinning and mature fronds need different RH; cool temperatures.",
             50, 60, 85, 95, 12, 30, 1800, 20, 300);
        out->fruit_days = 14;
        break;
    case 16:
        fill(out, "nameko", "Nameko", "Pholiota microspora",
             "Gourmet",
             "Cool fruiting; amber, naturally glossy caps require steady high humidity without direct drafts.",
             55, 65, 90, 95, 12, 30, 1800, 20, 300);
        break;
    case 17:
        fill(out, "beech_shimeji", "Beech / Shimeji", "Hypsizygus marmoreus",
             "Gourmet",
             "Advanced, cool-fruiting shimeji; long maturation and careful temperature control required.",
             55, 60, 90, 95, 12, 30, 1800, 20, 300);
        out->pin_days = 9;
        out->fruit_days = 12;
        break;
    case 18:
        fill(out, "wood_ear", "Wood Ear", "Auricularia cornea",
             "Gourmet",
             "Warm-climate jelly fungus on hardwood; needs moisture and air exchange without drying.",
             72, 86, 80, 90, 12, 30, 1800, 20, 300);
        break;
    case 19:
        fill(out, "white_button", "White Button", "Agaricus bisporus",
             "Specialty",
             "Compost-and-casing crop rather than a sawdust block; fruiting requires cool temperatures.",
             60, 66, 85, 90, 0, 30, 1800, 20, 300);
        out->led_brightness = 0;
        break;
    case 20:
        fill(out, "shaggy_mane", "Shaggy Mane", "Coprinus comatus",
             "Specialty",
             "Advanced compost/casing crop; fruiting bodies deteriorate rapidly after harvest.",
             61, 70, 80, 90, 10, 30, 1800, 20, 300);
        out->fruit_days = 5;
        break;
    default:
        fill(out, "almond", "Almond Agaricus", "Agaricus subrufescens",
             "Specialty",
             "Warm compost-and-casing Agaricus; no required LED photoperiod; fruiting RH ~80-85%.",
             72, 77, 80, 85, 0, 30, 1800, 20, 300);
        out->led_brightness = 0;
        out->fruit_days = 12;
        break;
    }
}

static void nvs_key(const char *id, char *out, size_t len)
{
    snprintf(out, len, "p_%s", id);
}

static void sd_path(const char *id, char *out, size_t len)
{
    snprintf(out, len, "/sdcard/myco/profiles/%s.json", id);
}

static void sanitize(char *text)
{
    if (text == NULL) {
        return;
    }
    for (char *p = text; *p; p++) {
        if (*p == '"' || *p == '\\' || *p == '\n' || *p == '\r') {
            *p = ' ';
        }
    }
}

static void to_json(const profile_t *p, char *out, size_t len)
{
    profile_t clean = *p;
    sanitize(clean.name);
    sanitize(clean.scientific);
    sanitize(clean.category);
    sanitize(clean.notes);
    snprintf(out, len,
             "{\"id\":\"%s\",\"name\":\"%s\",\"sci\":\"%s\",\"cat\":\"%s\",\"notes\":\"%s\","
             "\"t0\":%d,\"t1\":%d,\"rh0\":%d,\"rh1\":%d,\"lh\":%d,\"ls\":%d,\"led\":%d,"
             "\"ion\":%d,\"iev\":%d,\"con\":%d,\"cev\":%d,\"pd\":%d,\"fd\":%d}",
             clean.id, clean.name, clean.scientific, clean.category, clean.notes,
             clean.temp_low_f, clean.temp_high_f, clean.rh_low, clean.rh_high,
             clean.light_hours, clean.light_start_min, clean.led_brightness, clean.intake_on_s,
             clean.intake_every_s, clean.circ_on_s, clean.circ_every_s, clean.pin_days,
             clean.fruit_days);
}

static bool json_str(const char *json, const char *key, char *out, size_t out_len)
{
    char pattern[24];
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
    char pattern[24];
    snprintf(pattern, sizeof(pattern), "\"%s\":", key);
    const char *start = strstr(json, pattern);
    if (start == NULL) {
        return fallback;
    }
    return atoi(start + strlen(pattern));
}

static bool from_json(const char *json, profile_t *p)
{
    if (json == NULL || p == NULL || !json_str(json, "id", p->id, sizeof(p->id))) {
        return false;
    }
    json_str(json, "name", p->name, sizeof(p->name));
    json_str(json, "sci", p->scientific, sizeof(p->scientific));
    json_str(json, "cat", p->category, sizeof(p->category));
    json_str(json, "notes", p->notes, sizeof(p->notes));
    p->temp_low_f = json_int(json, "t0", p->temp_low_f);
    p->temp_high_f = json_int(json, "t1", p->temp_high_f);
    p->rh_low = json_int(json, "rh0", p->rh_low);
    p->rh_high = json_int(json, "rh1", p->rh_high);
    p->light_hours = json_int(json, "lh", p->light_hours);
    p->light_start_min = json_int(json, "ls", 7 * 60);
    p->led_brightness = json_int(json, "led", p->led_brightness);
    p->intake_on_s = json_int(json, "ion", p->intake_on_s);
    p->intake_every_s = json_int(json, "iev", p->intake_every_s);
    p->circ_on_s = json_int(json, "con", p->circ_on_s);
    p->circ_every_s = json_int(json, "cev", p->circ_every_s);
    p->pin_days = json_int(json, "pd", p->pin_days);
    p->fruit_days = json_int(json, "fd", p->fruit_days);
    p->pin_rh_low = p->rh_low + 1;
    p->pin_rh_high = p->rh_high;
    p->fruit_rh_low = p->rh_low;
    p->fruit_rh_high = p->rh_high;
    p->recover_rh_low = p->rh_low > 4 ? p->rh_low - 4 : 0;
    p->recover_rh_high = p->rh_high > 3 ? p->rh_high - 3 : p->rh_high;
    return p->name[0] != '\0';
}

static bool load_saved(const char *id, profile_t *p)
{
    char key[16];
    char json[640];
    nvs_key(id, key, sizeof(key));
    if (storage_nvs_get_str(key, json, sizeof(json)) && from_json(json, p)) {
        return true;
    }
    if (storage_sd_mounted()) {
        char path[80];
        sd_path(id, path, sizeof(path));
        if (storage_read_text(path, json, sizeof(json)) && from_json(json, p)) {
            return true;
        }
    }
    return false;
}

static bool persist_profile(const profile_t *p)
{
    char key[16];
    char json[640];
    nvs_key(p->id, key, sizeof(key));
    to_json(p, json, sizeof(json));
    const bool nvs_ok = storage_nvs_set_str(key, json);
    if (storage_sd_mounted()) {
        char path[80];
        sd_path(p->id, path, sizeof(path));
        storage_write_atomic(path, json);
    }
    return nvs_ok;
}

static void persist_user_ids(void)
{
    char list[1024] = {0};
    for (int i = PROFILE_BUILTIN; i < s_count; i++) {
        if (list[0] != '\0') {
            strncat(list, ",", sizeof(list) - strlen(list) - 1);
        }
        strncat(list, s_profiles[i].id, sizeof(list) - strlen(list) - 1);
    }
    storage_nvs_set_str("user_ids", list);
    storage_nvs_set_i32("user_count", s_count - PROFILE_BUILTIN);
}

static void clamp_profile(profile_t *p)
{
    if (p->temp_low_f < 40) {
        p->temp_low_f = 40;
    }
    if (p->temp_high_f > 95) {
        p->temp_high_f = 95;
    }
    if (p->temp_low_f > p->temp_high_f) {
        p->temp_high_f = p->temp_low_f;
    }
    if (p->rh_low < 50) {
        p->rh_low = 50;
    }
    if (p->rh_high > 98) {
        p->rh_high = 98;
    }
    if (p->rh_low > p->rh_high) {
        p->rh_high = p->rh_low;
    }
    if (p->light_hours < 0) {
        p->light_hours = 0;
    }
    if (p->light_hours > 24) {
        p->light_hours = 24;
    }
    if (p->light_start_min < 0 || p->light_start_min >= 24 * 60) {
        p->light_start_min = 7 * 60;
    }
    if (p->led_brightness < 0) {
        p->led_brightness = 0;
    }
    if (p->led_brightness > 100) {
        p->led_brightness = 100;
    }
    if (p->intake_on_s < 5) {
        p->intake_on_s = 5;
    }
    if (p->intake_every_s < 60) {
        p->intake_every_s = 60;
    }
    if (p->circ_on_s < 5) {
        p->circ_on_s = 5;
    }
    if (p->circ_every_s < 60) {
        p->circ_every_s = 60;
    }
    if (p->pin_days < 1) {
        p->pin_days = 1;
    }
    if (p->fruit_days < 1) {
        p->fruit_days = 1;
    }
    p->pin_rh_low = p->rh_low + 1;
    p->pin_rh_high = p->rh_high;
    p->fruit_rh_low = p->rh_low;
    p->fruit_rh_high = p->rh_high;
    p->recover_rh_low = p->rh_low > 4 ? p->rh_low - 4 : 0;
    p->recover_rh_high = p->rh_high > 3 ? p->rh_high - 3 : p->rh_high;
}

void profiles_init(void)
{
    s_count = PROFILE_BUILTIN;
    for (int i = 0; i < PROFILE_BUILTIN; i++) {
        load_factory_one(i, &s_profiles[i]);
        profile_t saved = s_profiles[i];
        if (load_saved(s_profiles[i].id, &saved)) {
            strncpy(saved.id, s_profiles[i].id, sizeof(saved.id) - 1);
            clamp_profile(&saved);
            s_profiles[i] = saved;
        }
    }

    char ids[1024] = {0};
    storage_nvs_get_str("user_ids", ids, sizeof(ids));
    char *cursor = ids;
    while (cursor != NULL && *cursor != '\0' && s_count < PROFILE_MAX) {
        char *comma = strchr(cursor, ',');
        if (comma != NULL) {
            *comma = '\0';
        }
        profile_t user;
        memset(&user, 0, sizeof(user));
        fill(&user, cursor, "New Profile", "User profile", "Custom",
             "User created profile.", 60, 70, 88, 93, 12, 30, 1800, 20, 300);
        if (load_saved(cursor, &user)) {
            strncpy(user.id, cursor, sizeof(user.id) - 1);
            clamp_profile(&user);
            s_profiles[s_count++] = user;
        }
        cursor = comma != NULL ? comma + 1 : NULL;
    }

    int32_t fresh_air_migrated = 0;
    if (!storage_nvs_get_i32("fa_30m", &fresh_air_migrated) || fresh_air_migrated != 1) {
        for (int i = 0; i < s_count; i++) {
            if (s_profiles[i].intake_every_s != 1800) {
                s_profiles[i].intake_every_s = 1800;
                persist_profile(&s_profiles[i]);
            }
        }
        storage_nvs_set_i32("fa_30m", 1);
        ESP_LOGI(TAG, "Fresh air interval set to 30 min for all profiles");
    }

    if (storage_sd_mounted()) {
        char body[256];
        snprintf(body, sizeof(body),
                 "{\"count\":%d,\"note\":\"Compiled presets remain available if SD is missing.\"}",
                 s_count);
        storage_write_atomic("/sdcard/myco/profiles/presets.json", body);
    }
    ESP_LOGI(TAG, "Loaded %d profiles", s_count);
}

int profiles_count(void)
{
    return s_count;
}

const profile_t *profiles_get(int index)
{
    if (index < 0 || index >= s_count) {
        return NULL;
    }
    return &s_profiles[index];
}

const profile_t *profiles_find(const char *id)
{
    if (id == NULL) {
        return NULL;
    }
    for (int i = 0; i < s_count; i++) {
        if (strcmp(s_profiles[i].id, id) == 0) {
            return &s_profiles[i];
        }
    }
    return NULL;
}

bool profiles_is_user(int index)
{
    return index >= PROFILE_BUILTIN && index < s_count;
}

bool profiles_save(int index, const profile_t *profile)
{
    if (profile == NULL || index < 0 || index >= s_count) {
        return false;
    }
    profile_t next = *profile;
    strncpy(next.id, s_profiles[index].id, sizeof(next.id) - 1);
    clamp_profile(&next);
    if (!persist_profile(&next)) {
        return false;
    }
    s_profiles[index] = next;
    ESP_LOGI(TAG, "Saved profile %s", next.id);
    grow_apply_profile(&next);
    return true;
}

int profiles_create_user(void)
{
    if (s_count >= PROFILE_MAX) {
        return -1;
    }
    int serial = 1;
    char id[16];
    do {
        snprintf(id, sizeof(id), "user%02d", serial++);
    } while (profiles_find(id) != NULL && serial < 100);

    profile_t user;
    fill(&user, id, "New Profile", "User profile", "Custom",
         "User created profile.", 60, 70, 88, 93, 12, 30, 1800, 20, 300);
    s_profiles[s_count] = user;
    const int index = s_count++;
    persist_profile(&user);
    persist_user_ids();
    ESP_LOGI(TAG, "Created user profile %s", id);
    return index;
}

bool profiles_delete(int index)
{
    if (!profiles_is_user(index)) {
        return false;
    }

    char id[16];
    strncpy(id, s_profiles[index].id, sizeof(id) - 1);
    id[sizeof(id) - 1] = '\0';

    char key[16];
    nvs_key(id, key, sizeof(key));
    storage_nvs_erase_key(key);
    if (storage_sd_mounted()) {
        char path[80];
        sd_path(id, path, sizeof(path));
        unlink(path);
    }

    for (int i = index; i < s_count - 1; i++) {
        s_profiles[i] = s_profiles[i + 1];
    }
    s_count--;
    persist_user_ids();
    profiles_backup_clear_id(id);
    ESP_LOGI(TAG, "Deleted user profile %s", id);
    return true;
}

bool profiles_restore(int index)
{
    if (index < 0 || index >= s_count) {
        return false;
    }
    if (index < PROFILE_BUILTIN) {
        char key[16];
        nvs_key(s_profiles[index].id, key, sizeof(key));
        storage_nvs_erase_key(key);
        load_factory_one(index, &s_profiles[index]);
        if (storage_sd_mounted()) {
            persist_profile(&s_profiles[index]);
        }
        ESP_LOGI(TAG, "Restored factory profile %s", s_profiles[index].id);
        return true;
    }

    profile_t user;
    fill(&user, s_profiles[index].id, "New Profile", "User profile", "Custom",
         "User created profile.", 60, 70, 88, 93, 12, 30, 1800, 20, 300);
    return profiles_save(index, &user);
}

static unsigned profile_hash(const char *id)
{
    unsigned hash = 2166136261u;
    if (id == NULL) {
        return hash;
    }
    while (*id) {
        hash ^= (unsigned char)*id++;
        hash *= 16777619u;
    }
    return hash;
}

static void backup_nvs_key(const char *id, int slot, char *out, size_t len)
{
    snprintf(out, len, "b%04x_%d", profile_hash(id) & 0xffff, slot);
}

static void backup_sd_dir(const char *id, char *out, size_t len)
{
    snprintf(out, len, "/sdcard/myco/backups/profiles/%s", id);
}

static void backup_sd_path(const char *id, int slot, char *out, size_t len)
{
    snprintf(out, len, "/sdcard/myco/backups/profiles/%s/%d.json", id, slot);
}

static bool backup_read_slot(const char *id, int slot, char *name, size_t name_len, profile_t *profile)
{
    char json[768];
    json[0] = '\0';
    if (storage_sd_mounted()) {
        char path[96];
        backup_sd_path(id, slot, path, sizeof(path));
        storage_read_text(path, json, sizeof(json));
    }
    if (json[0] == '\0') {
        char key[16];
        backup_nvs_key(id, slot, key, sizeof(key));
        storage_nvs_get_str(key, json, sizeof(json));
    }
    if (json[0] == '\0') {
        return false;
    }
    if (name && name_len) {
        if (!json_str(json, "backup", name, name_len)) {
            snprintf(name, name_len, "Backup %d", slot + 1);
        }
    }
    if (profile) {
        if (!from_json(json, profile)) {
            return false;
        }
        strncpy(profile->id, id, sizeof(profile->id) - 1);
        clamp_profile(profile);
    }
    return true;
}

static bool backup_write_slot(const char *id, int slot, const char *name, const profile_t *profile)
{
    char json[768];
    char body[640];
    to_json(profile, body, sizeof(body));
    char clean[PROFILE_BACKUP_NAME];
    strncpy(clean, name && name[0] ? name : "Backup", sizeof(clean) - 1);
    clean[sizeof(clean) - 1] = '\0';
    sanitize(clean);
    snprintf(json, sizeof(json), "{\"backup\":\"%s\",%s", clean, body + 1);

    bool ok = false;
    if (storage_sd_mounted()) {
        mkdir("/sdcard/myco/backups/profiles", 0775);
        char dir[96];
        backup_sd_dir(id, dir, sizeof(dir));
        mkdir(dir, 0775);
        char path[96];
        backup_sd_path(id, slot, path, sizeof(path));
        ok = storage_write_atomic(path, json);
    }
    char key[16];
    backup_nvs_key(id, slot, key, sizeof(key));
    if (storage_nvs_set_str(key, json)) {
        ok = true;
    }
    return ok;
}

static void profiles_backup_clear_id(const char *id)
{
    if (id == NULL) {
        return;
    }
    for (int slot = 0; slot < PROFILE_BACKUP_MAX; slot++) {
        char key[16];
        backup_nvs_key(id, slot, key, sizeof(key));
        storage_nvs_erase_key(key);
        if (storage_sd_mounted()) {
            char path[96];
            backup_sd_path(id, slot, path, sizeof(path));
            unlink(path);
        }
    }
}

int profiles_backup_count(int index)
{
    const profile_t *profile = profiles_get(index);
    if (profile == NULL) {
        return 0;
    }
    int count = 0;
    for (int slot = 0; slot < PROFILE_BACKUP_MAX; slot++) {
        if (!backup_read_slot(profile->id, slot, NULL, 0, NULL)) {
            break;
        }
        count++;
    }
    return count;
}

bool profiles_backup_name(int index, int backup, char *out, size_t out_len)
{
    const profile_t *profile = profiles_get(index);
    if (profile == NULL || out == NULL || out_len == 0) {
        return false;
    }
    return backup_read_slot(profile->id, backup, out, out_len, NULL);
}

bool profiles_backup_save(int index, const char *name)
{
    const profile_t *profile = profiles_get(index);
    if (profile == NULL) {
        return false;
    }
    const int count = profiles_backup_count(index);
    if (count >= PROFILE_BACKUP_MAX) {
        return false;
    }
    return backup_write_slot(profile->id, count, name, profile);
}

bool profiles_backup_restore(int index, int backup)
{
    const profile_t *profile = profiles_get(index);
    if (profile == NULL) {
        return false;
    }
    profile_t restored;
    if (!backup_read_slot(profile->id, backup, NULL, 0, &restored)) {
        return false;
    }
    return profiles_save(index, &restored);
}

bool profiles_save_custom(const profile_t *profile)
{
    if (profile == NULL) {
        return false;
    }
    const profile_t *found = profiles_find(profile->id);
    if (found == NULL) {
        return false;
    }
    for (int i = 0; i < s_count; i++) {
        if (strcmp(s_profiles[i].id, profile->id) == 0) {
            return profiles_save(i, profile);
        }
    }
    return false;
}
