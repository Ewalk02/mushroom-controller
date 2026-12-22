#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "profiles.h"
#include "settings.h"

#define LOGGER_SESSION_MAX 24

typedef struct {
    char id[24];
    char name[24];
    char species[16];
    char start[24];
    char end[24];
    char pinning[24];
    char fruiting[24];
    char recovery[24];
    char stage[16];
    bool active;
} logger_session_info_t;

void logger_start(void);
void logger_session_begin(const char *id, const profile_t *profile);
void logger_session_stage(const char *stage_name);
void logger_session_end(void);
void logger_session_resume(void);
void logger_log_profile_change(const profile_t *before, const profile_t *after);
void logger_log_settings_change(const settings_t *before, const settings_t *after);

int logger_list_sessions(logger_session_info_t *out, int max_count);
bool logger_read_session(const char *id, logger_session_info_t *out);
bool logger_dump_session(const char *id, char *dest_out, size_t dest_len);
bool logger_dump_all(char *dest_out, size_t dest_len);
bool logger_export_csv(void);
