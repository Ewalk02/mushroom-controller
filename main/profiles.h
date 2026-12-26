#pragma once

#include <stdbool.h>
#include <stddef.h>

#define PROFILE_BUILTIN 22
#define PROFILE_MAX 100
#define PROFILE_BACKUP_MAX 8
#define PROFILE_BACKUP_NAME 24

typedef struct {
    char id[16];
    char name[24];
    char scientific[32];
    char category[16];
    char notes[128];
    int temp_low_f;
    int temp_high_f;
    int rh_low;
    int rh_high;
    int light_hours;
    int light_start_min;
    int led_brightness;
    int intake_on_s;
    int intake_every_s;
    int circ_on_s;
    int circ_every_s;
    int pin_rh_low;
    int pin_rh_high;
    int fruit_rh_low;
    int fruit_rh_high;
    int recover_rh_low;
    int recover_rh_high;
    int pin_days;
    int fruit_days;
} profile_t;

void profiles_init(void);
int profiles_count(void);
const profile_t *profiles_get(int index);
const profile_t *profiles_find(const char *id);
bool profiles_is_user(int index);
bool profiles_save(int index, const profile_t *profile);
int profiles_create_user(void);
bool profiles_delete(int index);
bool profiles_restore(int index);
bool profiles_save_custom(const profile_t *profile);
int profiles_backup_count(int index);
bool profiles_backup_name(int index, int backup, char *out, size_t out_len);
bool profiles_backup_save(int index, const char *name);
bool profiles_backup_restore(int index, int backup);
