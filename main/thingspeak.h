#pragma once

#include <stdbool.h>
#include <stddef.h>

#define THINGSPEAK_CHANNEL_MAX 16
#define THINGSPEAK_KEY_MAX     33
#define THINGSPEAK_STATUS_MAX  96
#define THINGSPEAK_TIME_MAX    32
#define THINGSPEAK_INTERVAL_S  1800

typedef struct {
    bool enabled;
    bool key_saved;
    bool last_ok;
    char channel_id[THINGSPEAK_CHANNEL_MAX];
    char write_key[THINGSPEAK_KEY_MAX];
    char last_status[THINGSPEAK_STATUS_MAX];
    char last_time[THINGSPEAK_TIME_MAX];
} thingspeak_config_t;

void thingspeak_init(void);
void thingspeak_start(void);
thingspeak_config_t thingspeak_get(void);
bool thingspeak_save(bool enabled, const char *channel_id, const char *write_key);
bool thingspeak_set_enabled(bool enabled);
bool thingspeak_clear(void);
void thingspeak_request_now(void);
bool thingspeak_valid_channel(const char *channel_id);
bool thingspeak_valid_key(const char *write_key);
