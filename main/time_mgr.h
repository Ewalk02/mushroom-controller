#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <time.h>

void time_mgr_init(void);
void time_mgr_set_timezone(const char *tz);
void time_mgr_start_sntp(void);
void time_mgr_poll(void);
bool time_mgr_valid(void);
bool time_mgr_synced(void);
void time_mgr_format(char *out, size_t len);
bool time_mgr_set_manual(int year, int month, int day, int hour, int minute);
int time_mgr_minutes_now(void);
const char *time_mgr_status(void);
