#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    APP_BOOT = 0,
    APP_FIRST_TIME_SETUP,
    APP_IDLE,
    APP_GROW_ACTIVE,
    APP_GROW_PAUSED,
    APP_MANUAL_CONTROL,
    APP_FAULT,
    APP_RECOVERY,
    APP_MAINTENANCE_UPDATE,
} app_state_t;

typedef struct {
    app_state_t state;
    bool misting;
    bool intake;
    bool circulation;
    bool led;
    float rh_filtered;
    char fault[80];
    uint32_t mist_cycles;
    uint32_t dry_air_cycles;
    uint32_t intake_runtime_s;
    uint32_t mist_runtime_s;
    int intake_next_s;
    int circ_next_s;
    int circ_remain_s;
    int light_setpoint;
    int led_pwm;
    bool led_override;
    int led_override_remain_s;
} control_status_t;

void control_start(void);
void control_set_manual(bool manual);
void control_set_maintenance(bool maintenance);
void control_toggle_home_led(void);
control_status_t control_get(void);
void control_clear_fault(void);
const char *control_state_name(app_state_t state);
