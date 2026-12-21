#pragma once

#include <stdbool.h>

#define PROFILE_BUILTIN 12
#define PROFILE_MAX 20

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
bool profiles_restore(int index);
bool profiles_save_custom(const profile_t *profile);
