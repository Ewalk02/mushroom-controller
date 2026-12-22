#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

typedef enum {
    OUTPUT_MISTER = 0,
    OUTPUT_LED,
    OUTPUT_INTAKE,
    OUTPUT_CIRCULATION,
    OUTPUT_CIRCULATION2,
    OUTPUT_SPARE1,
    OUTPUT_COUNT,
} output_id_t;

typedef enum {
    OUTPUT_STOP_NONE = 0,
    OUTPUT_STOP_USER,
    OUTPUT_STOP_TIMEOUT,
    OUTPUT_STOP_BLOCKED,
    OUTPUT_STOP_FAULT,
} output_stop_reason_t;

typedef struct {
    bool on[OUTPUT_COUNT];
    uint8_t led_percent;
    bool mister_allowed;
    bool circ2_allowed;
    bool spare_allowed;
    bool led_pwm_ready;
    bool armed;
    bool manual;
} output_status_t;

void outputs_init(void);
void outputs_arm(void);
void outputs_reclaim(void);
void outputs_set_mister_allowed(bool allowed);
void outputs_set_circ2_allowed(bool allowed);
void outputs_set_spare_allowed(bool allowed);
void outputs_set_manual(bool manual);
esp_err_t outputs_set(output_id_t id, bool on);
esp_err_t outputs_toggle(output_id_t id);
void outputs_set_led_percent(uint8_t percent);
void outputs_all_off(output_stop_reason_t reason);
void outputs_set_update_lock(bool locked);
void outputs_service(void);
void outputs_get_status(output_status_t *out);
bool outputs_is_on(output_id_t id);
const char *outputs_name(output_id_t id);
int outputs_gpio_number(output_id_t id);
int outputs_pad_level(output_id_t id);
