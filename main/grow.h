#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "profiles.h"

typedef enum {
    GROW_STAGE_PINNING = 0,
    GROW_STAGE_FRUITING,
    GROW_STAGE_RECOVERY,
} grow_stage_t;

typedef enum {
    GROW_IDLE = 0,
    GROW_ACTIVE,
    GROW_PAUSED,
} grow_run_t;

typedef struct {
    char id[24];
    profile_t profile;
    grow_stage_t stage;
    grow_run_t run;
    int flush;
    int harvests;
    float harvest_g;
    int64_t start_epoch;
    bool start_clock_valid;
} grow_session_t;

void grow_init(void);
bool grow_start(const profile_t *profile);
bool grow_pause(void);
bool grow_resume(void);
bool grow_stop(void);
bool grow_set_stage(grow_stage_t stage);
bool grow_add_harvest(float grams);
bool grow_next_flush(void);
bool grow_save_as_custom(void);
bool grow_apply_profile(const profile_t *profile);
bool grow_flush(void);
grow_session_t grow_get(void);
const char *grow_stage_name(grow_stage_t stage);
bool grow_is_controlling(void);
