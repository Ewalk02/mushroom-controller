#pragma once

#include <stdbool.h>
#include <stddef.h>

#define CRASH_LOG_MAX 32

typedef struct {
    int number;
    char time[24];
    char reason[24];
} crash_log_item_t;

void crash_log_capture(void);
void crash_log_poll(void);
int crash_log_count(void);
bool crash_log_get(int newest_index, crash_log_item_t *out);
