#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int rh_low;
    int rh_high;
    int rh_cutoff;
    int mist_max_s;
    int mist_min_off_s;
    int mist_purge_s;
    int intake_on_s;
    int intake_every_s;
    int circ_on_s;
    int circ_every_s;
    int led_on_min;
    int led_off_min;
    int led_brightness;
    bool led_fade;
    bool circ2_installed;
    bool auto_stage;
    char timezone[48];
    char wifi_ssid[33];
    bool wifi_configured;
    bool setup_done;
} settings_t;

void settings_init(void);
settings_t settings_get(void);
bool settings_save(const settings_t *settings);
bool settings_save_quiet(const settings_t *settings);
bool settings_flush(void);
bool settings_set_wifi(const char *ssid, const char *password);
bool settings_get_wifi_password(char *out, int out_len);
void settings_clear_wifi(void);
bool settings_mark_setup_done(void);
bool settings_factory_reset(void);
const char *settings_api_token(void);
