#include "control.h"

#include <stdio.h>
#include <string.h>

#include "board_config.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "grow.h"
#include "outputs.h"
#include "sensors.h"
#include "settings.h"
#include "time_mgr.h"

static const char *TAG = "control";
static control_status_t s_status;
static bool s_manual;
static bool s_maintenance;
static int64_t s_mist_started_us;
static int64_t s_mist_stopped_us;
static int64_t s_intake_cycle_us;
static int64_t s_circ_cycle_us;
static int64_t s_last_tick_us;
static float s_rh_filt;
static bool s_have_rh;
static int s_led_pwm;
static bool s_idle_led_on;
static bool s_led_override_active;
static bool s_led_override_on;
static int64_t s_led_override_until_us;
static grow_run_t s_last_grow_run = GROW_IDLE;
static int64_t s_low_current_log_us;

static void set_fault(const char *msg)
{
    strncpy(s_status.fault, msg, sizeof(s_status.fault) - 1);
    s_status.state = APP_FAULT;
    outputs_set(OUTPUT_MISTER, false);
    ESP_LOGE(TAG, "%s", msg);
}

static int led_drive_for_light(int light_target, const sensor_reading_t *sensors)
{
    const int step = 4;
    const int deadband = 3;

    if (light_target < 0) {
        light_target = 0;
    }
    if (light_target > 100) {
        light_target = 100;
    }
    s_status.light_setpoint = light_target;

    if (light_target == 0) {
        if (s_led_pwm > step) {
            s_led_pwm -= step;
        } else {
            s_led_pwm = 0;
        }
    } else if (sensors != NULL && sensors->light_present) {
        const int measured = sensors->light_percent;
        if (measured + deadband < light_target) {
            s_led_pwm += step;
        } else if (measured > light_target + deadband) {
            s_led_pwm -= step;
        }
    }

    if (s_led_pwm < 0) {
        s_led_pwm = 0;
    }
    if (s_led_pwm > 100) {
        s_led_pwm = 100;
    }
    s_status.led_pwm = s_led_pwm;
    return s_led_pwm;
}

static void apply_outputs(bool mist, bool intake, bool circ, bool circ2, int led_percent)
{
    outputs_set(OUTPUT_INTAKE, intake);
    outputs_set(OUTPUT_MISTER, mist);
    outputs_set(OUTPUT_CIRCULATION, circ);
    outputs_set(OUTPUT_CIRCULATION2, circ2);
    if (led_percent > 0) {
        outputs_set(OUTPUT_LED, true);
        outputs_set_led_percent((uint8_t)led_percent);
    } else {
        outputs_set_led_percent(0);
        outputs_set(OUTPUT_LED, false);
    }
    s_status.misting = mist;
    s_status.intake = intake;
    s_status.circulation = circ;
    s_status.led = led_percent > 0;
}

static int led_target(const settings_t *settings)
{
    const int now = time_mgr_minutes_now();
    if (now < 0) {
        /* Absolute time is invalid. Lighting fallback: LEDs stay off. */
        return 0;
    }
    const int on = settings->led_on_min;
    const int off = settings->led_off_min;
    const bool lit = (on < off) ? (now >= on && now < off) : (now >= on || now < off);
    if (!lit) {
        return 0;
    }

    int window = off - on;
    if (window <= 0) {
        window += 24 * 60;
    }
    int fade = 30;
    if (window < fade * 2) {
        fade = window / 2;
    }
    if (fade < 1) {
        return settings->led_brightness;
    }
    int elapsed_on = now - on;
    if (elapsed_on < 0) {
        elapsed_on += 24 * 60;
    }
    int remain_off = off - now;
    if (remain_off < 0) {
        remain_off += 24 * 60;
    }

    if (elapsed_on < fade) {
        return (settings->led_brightness * (elapsed_on + 1)) / fade;
    }
    if (remain_off <= fade) {
        return (settings->led_brightness * remain_off) / fade;
    }
    return settings->led_brightness;
}

static void control_tick(void)
{
    const settings_t settings = settings_get();
    sensor_reading_t sensors;
    sensors_get(&sensors);
    outputs_set_mister_allowed(sensors.ina_present);
    outputs_set_circ2_allowed(settings.circ2_installed);

    const int64_t now = esp_timer_get_time();
    const uint32_t dt_s = s_last_tick_us ? (uint32_t)((now - s_last_tick_us) / 1000000) : 0;
    s_last_tick_us = now;

    if (sensors.sht_valid) {
        if (!s_have_rh) {
            s_rh_filt = sensors.humidity_rh;
            s_have_rh = true;
        } else {
            s_rh_filt = (s_rh_filt * 0.7f) + (sensors.humidity_rh * 0.3f);
        }
        s_status.rh_filtered = s_rh_filt;
    }

    if (s_maintenance) {
        s_status.state = APP_MAINTENANCE_UPDATE;
        apply_outputs(false, false, false, false, 0);
        return;
    }

    if (s_manual) {
        s_status.state = APP_MANUAL_CONTROL;
        return;
    }

    if (s_status.state == APP_FAULT) {
        apply_outputs(false, false, false, false, led_drive_for_light(0, &sensors));
        return;
    }

    const grow_session_t grow = grow_get();
    if (grow.run != s_last_grow_run) {
        s_idle_led_on = false;
        s_led_override_active = false;
        s_last_grow_run = grow.run;
    }

    int light_target = 0;
    if (grow.run == GROW_IDLE) {
        light_target = s_idle_led_on ? settings.led_brightness : 0;
        s_status.led_override = false;
        s_status.led_override_remain_s = 0;
    } else {
        if (s_led_override_active && now >= s_led_override_until_us) {
            s_led_override_active = false;
        }
        if (s_led_override_active) {
            light_target = s_led_override_on ? settings.led_brightness : 0;
            s_status.led_override = true;
            s_status.led_override_remain_s = (int)((s_led_override_until_us - now + 999999) / 1000000);
        } else {
            light_target = led_target(&settings);
            s_status.led_override = false;
            s_status.led_override_remain_s = 0;
        }
    }
    const int led_pwm = led_drive_for_light(light_target, &sensors);

    if (!grow_is_controlling()) {
        s_status.state = grow.run == GROW_PAUSED ? APP_GROW_PAUSED : APP_IDLE;
        apply_outputs(false, false, false, false, led_pwm);
        return;
    }

    s_status.state = APP_GROW_ACTIVE;

    if (!sensors.sht_valid) {
        apply_outputs(false, false, false, false, led_pwm);
        ESP_LOGW(TAG, "Humidity sensor invalid; mister held OFF");
        return;
    }
    if (s_rh_filt >= (float)settings.rh_cutoff) {
        if (outputs_is_on(OUTPUT_MISTER)) {
            s_mist_stopped_us = now;
        }
        apply_outputs(false, false, false, false, led_pwm);
        return;
    }

    bool mist = outputs_is_on(OUTPUT_MISTER);
    if (!mist && s_rh_filt < (float)settings.rh_low) {
        const bool off_ok = s_mist_stopped_us == 0 ||
                            (now - s_mist_stopped_us) >= ((int64_t)settings.mist_min_off_s * 1000000);
        if (off_ok && sensors.ina_present) {
            mist = true;
            s_mist_started_us = now;
            s_status.mist_cycles++;
        }
    }
    if (mist) {
        const int64_t on_us = now - s_mist_started_us;
        if (s_rh_filt >= (float)settings.rh_high ||
            on_us >= ((int64_t)settings.mist_max_s * 1000000)) {
            mist = false;
            s_mist_stopped_us = now;
        }
        if (sensors.ina_valid && on_us > 3000000 && sensors.current_ma > 2000.0f) {
            set_fault("Mister current high");
            return;
        }
    }

    bool intake = false;
    if (settings.mist_purge_s > 0 && s_mist_stopped_us > 0 &&
        (now - s_mist_stopped_us) < ((int64_t)settings.mist_purge_s * 1000000)) {
        intake = true;
    }

    if (s_intake_cycle_us == 0) {
        s_intake_cycle_us = now;
    }
    const int64_t elapsed = now - s_intake_cycle_us;
    if (elapsed < ((int64_t)settings.intake_on_s * 1000000)) {
        intake = true;
    } else if (elapsed >= ((int64_t)settings.intake_every_s * 1000000)) {
        s_intake_cycle_us = now;
        s_status.dry_air_cycles++;
        intake = true;
    }

    bool circ = false;
    if (s_circ_cycle_us == 0) {
        s_circ_cycle_us = now;
    }
    const int64_t circ_elapsed = now - s_circ_cycle_us;
    if (circ_elapsed < ((int64_t)settings.circ_on_s * 1000000)) {
        circ = true;
    } else if (circ_elapsed >= ((int64_t)settings.circ_every_s * 1000000)) {
        s_circ_cycle_us = now;
        circ = true;
    }

    if (mist) {
        intake = true;
    }

    apply_outputs(mist, intake, circ, false, led_pwm);

    if (mist && sensors.ina_valid &&
        sensors.current_ma < (float)BOARD_MISTER_LOW_CURRENT_MA &&
        (now - s_mist_started_us) > 3000000 &&
        (s_low_current_log_us == 0 || (now - s_low_current_log_us) > 10000000)) {
        ESP_LOGW(TAG, "Mister commanded ON at %.0f mA, %.2f V, GPIO2=%d, RH %.1f%%. Check the water path.",
                 sensors.current_ma, sensors.bus_voltage_v,
                 gpio_get_level(BOARD_GPIO_MISTER), sensors.humidity_rh);
        s_low_current_log_us = now;
    }

    if (dt_s > 0) {
        if (s_status.intake) {
            s_status.intake_runtime_s += dt_s;
        }
        if (s_status.misting) {
            s_status.mist_runtime_s += dt_s;
        }
    }
}

static int cycle_remain_s(int64_t cycle_us, int period_s, int64_t now)
{
    if (period_s <= 0) {
        return 0;
    }
    if (cycle_us == 0) {
        return period_s;
    }
    const int elapsed = (int)((now - cycle_us) / 1000000);
    int remain = period_s - elapsed;
    if (remain < 0) {
        remain = 0;
    }
    return remain;
}

static void update_timing(void)
{
    const settings_t settings = settings_get();
    const int64_t now = esp_timer_get_time();
    s_status.intake_next_s = cycle_remain_s(s_intake_cycle_us, settings.intake_every_s, now);
    s_status.circ_next_s = cycle_remain_s(s_circ_cycle_us, settings.circ_every_s, now);
    if (s_circ_cycle_us == 0) {
        s_status.circ_remain_s = 0;
    } else {
        const int elapsed = (int)((now - s_circ_cycle_us) / 1000000);
        s_status.circ_remain_s = elapsed < settings.circ_on_s ? (settings.circ_on_s - elapsed) : 0;
    }
}

static void control_task(void *arg)
{
    (void)arg;
    s_status.state = APP_RECOVERY;
    while (true) {
        control_tick();
        update_timing();
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

void control_start(void)
{
    memset(&s_status, 0, sizeof(s_status));
    s_status.state = APP_BOOT;
    xTaskCreate(control_task, "control", 6144, NULL, 5, NULL);
}

void control_set_maintenance(bool maintenance)
{
    s_maintenance = maintenance;
    if (maintenance) {
        s_manual = false;
        outputs_set_manual(false);
        outputs_all_off(OUTPUT_STOP_USER);
        s_status.state = APP_MAINTENANCE_UPDATE;
    }
}

void control_set_manual(bool manual)
{
    if (s_maintenance) {
        return;
    }
    if (s_manual == manual) {
        return;
    }
    s_manual = manual;
    outputs_set_manual(manual);
    outputs_set_spare_allowed(manual);
}

void control_toggle_home_led(void)
{
    if (s_manual || s_maintenance) {
        return;
    }

    const grow_session_t grow = grow_get();
    if (grow.run == GROW_IDLE) {
        s_idle_led_on = !s_idle_led_on;
        s_led_override_active = false;
        return;
    }

    const bool currently_on = s_led_override_active ? s_led_override_on : s_status.led;
    s_led_override_on = !currently_on;
    s_led_override_active = true;
    s_led_override_until_us = esp_timer_get_time() + 15000000;
}

control_status_t control_get(void)
{
    return s_status;
}

void control_clear_fault(void)
{
    s_status.fault[0] = '\0';
    s_status.state = APP_IDLE;
}

const char *control_state_name(app_state_t state)
{
    switch (state) {
    case APP_BOOT: return "BOOT";
    case APP_FIRST_TIME_SETUP: return "SETUP";
    case APP_IDLE: return "IDLE";
    case APP_GROW_ACTIVE: return "GROW";
    case APP_GROW_PAUSED: return "PAUSED";
    case APP_MANUAL_CONTROL: return "MANUAL";
    case APP_FAULT: return "FAULT";
    case APP_RECOVERY: return "RECOVERY";
    case APP_MAINTENANCE_UPDATE: return "UPDATE";
    default: return "UNKNOWN";
    }
}
