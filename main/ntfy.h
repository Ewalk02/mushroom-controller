#pragma once

#include <stdbool.h>
#include <stddef.h>

#define NTFY_TOPIC_MAX   48
#define NTFY_TOKEN_MAX   65
#define NTFY_STATUS_MAX  96
#define NTFY_TIME_MAX    32
#define NTFY_SERVER_HOST "ntfy.sh"
#define NTFY_REPEAT_MIN_DEFAULT 30
#define NTFY_REPEAT_MIN_MIN     5
#define NTFY_REPEAT_MIN_MAX     240

typedef enum {
    NTFY_ALERT_MISTER = 0,
    NTFY_ALERT_DEW,
    NTFY_ALERT_HUMIDITY,
    NTFY_ALERT_PAUSE,
    NTFY_ALERT_FAULT,
    NTFY_ALERT_CRASH,
    NTFY_ALERT_COUNT
} ntfy_alert_t;

typedef struct {
    bool enabled;
    bool topic_saved;
    bool token_saved;
    bool last_ok;
    bool alert_on[NTFY_ALERT_COUNT];
    int repeat_min;
    char topic[NTFY_TOPIC_MAX];
    char last_status[NTFY_STATUS_MAX];
    char last_time[NTFY_TIME_MAX];
} ntfy_config_t;

void ntfy_init(void);
void ntfy_start(void);
ntfy_config_t ntfy_get(void);
bool ntfy_save(bool enabled, const char *topic, const char *token);
bool ntfy_set_enabled(bool enabled);
bool ntfy_set_alert(ntfy_alert_t alert, bool enabled);
bool ntfy_set_all_alerts(bool enabled);
bool ntfy_set_repeat_min(int minutes);
bool ntfy_clear(void);
void ntfy_request_test(void);
bool ntfy_valid_topic(const char *topic);
bool ntfy_valid_token(const char *token);
bool ntfy_valid_repeat_min(int minutes);
const char *ntfy_alert_name(ntfy_alert_t alert);
int ntfy_alerts_enabled_count(const ntfy_config_t *cfg);
