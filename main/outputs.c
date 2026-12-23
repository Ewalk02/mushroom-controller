#include "outputs.h"

#include <stdio.h>
#include <string.h>

#include "board_config.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static const char *TAG = "outputs";

typedef struct {
    const char *name;
    gpio_num_t pin;
    uint32_t timeout_ms;
    bool uses_pwm;
    bool requires_ina;
} output_desc_t;

static const output_desc_t s_desc[OUTPUT_COUNT] = {
    {"MISTER", BOARD_GPIO_MISTER, BOARD_MISTER_TIMEOUT_MS, false, true},
    {"LED LIGHTS", BOARD_GPIO_LED, BOARD_OUTPUT_TIMEOUT_MS, true, false},
    {"INTAKE FAN", BOARD_GPIO_INTAKE, BOARD_OUTPUT_TIMEOUT_MS, false, false},
    {"CIRCULATION FAN", BOARD_GPIO_CIRCULATION, BOARD_OUTPUT_TIMEOUT_MS, false, false},
    {"CIRC FAN 2", BOARD_GPIO_CIRCULATION2, BOARD_OUTPUT_TIMEOUT_MS, false, false},
    {"SPARE 1", BOARD_GPIO_SPARE1, BOARD_OUTPUT_TIMEOUT_MS, false, false},
};

static SemaphoreHandle_t s_lock;
static bool s_armed;
static bool s_update_lock;
static bool s_led_ready;
static bool s_led_pwm_running;
static bool s_mister_allowed;
static bool s_circ2_allowed;
static bool s_spare_allowed;
static bool s_manual;
static bool s_on[OUTPUT_COUNT];
static uint8_t s_led_percent = BOARD_LED_DEFAULT_PERCENT;
static int64_t s_manual_deadline_us[OUTPUT_COUNT];

static bool led_pwm_init(void);

static uint32_t led_duty_for_percent(uint8_t percent)
{
    const uint32_t full_scale = 1U << BOARD_LED_PWM_BITS;
    return ((uint32_t)percent * full_scale) / 100U;
}

static void led_apply_duty(uint32_t duty)
{
    if (!s_led_ready) {
        gpio_set_level(BOARD_GPIO_LED, BOARD_OUTPUT_OFF_LEVEL);
        return;
    }
    if (duty == 0) {
        if (ledc_stop(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, 0) != ESP_OK) {
            ESP_LOGE(TAG, "LED PWM stop failed");
        }
        s_led_pwm_running = false;
        gpio_set_level(BOARD_GPIO_LED, BOARD_OUTPUT_OFF_LEVEL);
        return;
    }
    if (!s_led_pwm_running) {
        if (!led_pwm_init()) {
            s_led_ready = false;
            gpio_set_level(BOARD_GPIO_LED, BOARD_OUTPUT_OFF_LEVEL);
            ESP_LOGE(TAG, "LED PWM restart failed; GPIO3 held low");
            return;
        }
    }
    if (ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0, duty) != ESP_OK ||
            ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0) != ESP_OK) {
        ESP_LOGE(TAG, "LED PWM duty update failed");
    }
}

static void drive_pin(output_id_t id, bool on)
{
    if (s_desc[id].uses_pwm) {
        led_apply_duty(on ? led_duty_for_percent(s_led_percent) : 0);
    } else {
        gpio_set_level(s_desc[id].pin, on ? BOARD_OUTPUT_ON_LEVEL : BOARD_OUTPUT_OFF_LEVEL);
    }
    s_on[id] = on;
}

static void drive_all_low(void)
{
    for (int i = 0; i < OUTPUT_COUNT; i++) {
        drive_pin((output_id_t)i, false);
        s_manual_deadline_us[i] = 0;
    }
}

static void log_pads(const char *why)
{
    uint32_t led_duty = 0;
    if (s_led_ready) {
        led_duty = ledc_get_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_0);
    }
    ESP_LOGI(TAG,
             "%s pads mister GPIO%d=%d LED GPIO%d=%d intake GPIO%d=%d circulation GPIO%d=%d circ2 GPIO%d=%d spare1 GPIO%d=%d LED duty=%lu",
             why,
             (int)BOARD_GPIO_MISTER, gpio_get_level(BOARD_GPIO_MISTER),
             (int)BOARD_GPIO_LED, gpio_get_level(BOARD_GPIO_LED),
             (int)BOARD_GPIO_INTAKE, gpio_get_level(BOARD_GPIO_INTAKE),
             (int)BOARD_GPIO_CIRCULATION, gpio_get_level(BOARD_GPIO_CIRCULATION),
             (int)BOARD_GPIO_CIRCULATION2, gpio_get_level(BOARD_GPIO_CIRCULATION2),
             (int)BOARD_GPIO_SPARE1, gpio_get_level(BOARD_GPIO_SPARE1),
             (unsigned long)led_duty);
}

static bool led_pwm_init(void)
{
    const ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_10_BIT,
        .timer_num = LEDC_TIMER_0,
        .freq_hz = BOARD_LED_PWM_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    if (ledc_timer_config(&timer) != ESP_OK) {
        return false;
    }

    const ledc_channel_config_t channel = {
        .gpio_num = BOARD_GPIO_LED,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_0,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = LEDC_TIMER_0,
        .duty = 0,
        .hpoint = 0,
        .sleep_mode = LEDC_SLEEP_MODE_NO_ALIVE_NO_PD,
        .flags.output_invert = 0,
    };
    if (ledc_channel_config(&channel) != ESP_OK) {
        return false;
    }
    s_led_pwm_running = true;
    return true;
}

static uint64_t output_mask(void)
{
    return (1ULL << BOARD_GPIO_MISTER) |
           (1ULL << BOARD_GPIO_LED) |
           (1ULL << BOARD_GPIO_INTAKE) |
           (1ULL << BOARD_GPIO_CIRCULATION) |
           (1ULL << BOARD_GPIO_CIRCULATION2) |
           (1ULL << BOARD_GPIO_SPARE1);
}

void outputs_init(void)
{
    for (int i = 0; i < OUTPUT_COUNT; i++) {
        gpio_set_level(s_desc[i].pin, BOARD_OUTPUT_OFF_LEVEL);
    }

    const gpio_config_t cfg = {
        .pin_bit_mask = output_mask(),
        .mode = GPIO_MODE_INPUT_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_ENABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&cfg));

    for (int i = 0; i < OUTPUT_COUNT; i++) {
        gpio_hold_dis(s_desc[i].pin);
        gpio_set_drive_capability(s_desc[i].pin, GPIO_DRIVE_CAP_3);
        gpio_set_level(s_desc[i].pin, BOARD_OUTPUT_OFF_LEVEL);
        s_on[i] = false;
    }

    s_led_ready = led_pwm_init();
    if (!s_led_ready) {
        gpio_set_level(BOARD_GPIO_LED, BOARD_OUTPUT_OFF_LEVEL);
        ESP_LOGE(TAG, "LED PWM init failed; GPIO3 held low");
    }

    s_lock = xSemaphoreCreateMutex();
    ESP_ERROR_CHECK(s_lock ? ESP_OK : ESP_ERR_NO_MEM);
    s_armed = false;
    s_mister_allowed = false;
    s_circ2_allowed = false;
    s_spare_allowed = false;
    s_manual = false;
    s_led_percent = BOARD_LED_DEFAULT_PERCENT;
    ESP_LOGI(TAG, "All outputs driven OFF (active-high MOSFETs)");
    log_pads("Init");
}

void outputs_reclaim(void)
{
    const gpio_config_t cfg = {
        .pin_bit_mask = output_mask(),
        .mode = GPIO_MODE_INPUT_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_ENABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&cfg));

    for (int i = 0; i < OUTPUT_COUNT; i++) {
        gpio_hold_dis(s_desc[i].pin);
        gpio_set_drive_capability(s_desc[i].pin, GPIO_DRIVE_CAP_3);
        gpio_set_level(s_desc[i].pin, BOARD_OUTPUT_OFF_LEVEL);
        s_on[i] = false;
    }

    s_led_ready = led_pwm_init();
    if (!s_led_ready) {
        gpio_set_level(BOARD_GPIO_LED, BOARD_OUTPUT_OFF_LEVEL);
        ESP_LOGE(TAG, "LED PWM reclaim failed; GPIO3 held low");
    }
    drive_all_low();
    ESP_LOGI(TAG, "MOSFET pins reclaimed after display init");
    log_pads("Reclaim");
}

void outputs_arm(void)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_armed = true;
    xSemaphoreGive(s_lock);
    ESP_LOGI(TAG, "Outputs armed");
}

void outputs_set_mister_allowed(bool allowed)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_mister_allowed = allowed;
    if (!allowed && s_on[OUTPUT_MISTER]) {
        drive_pin(OUTPUT_MISTER, false);
    }
    xSemaphoreGive(s_lock);
}

void outputs_set_circ2_allowed(bool allowed)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_circ2_allowed = allowed;
    if (!allowed && s_on[OUTPUT_CIRCULATION2]) {
        drive_pin(OUTPUT_CIRCULATION2, false);
    }
    xSemaphoreGive(s_lock);
}

void outputs_set_spare_allowed(bool allowed)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_spare_allowed = allowed;
    if (!allowed && s_on[OUTPUT_SPARE1]) {
        drive_pin(OUTPUT_SPARE1, false);
    }
    xSemaphoreGive(s_lock);
}

void outputs_set_manual(bool manual)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_manual = manual;
    if (!manual) {
        for (int i = 0; i < OUTPUT_COUNT; i++) {
            s_manual_deadline_us[i] = 0;
        }
    }
    xSemaphoreGive(s_lock);
}

esp_err_t outputs_set(output_id_t id, bool on)
{
    if (id >= OUTPUT_COUNT) {
        return ESP_ERR_INVALID_ARG;
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (!s_armed) {
        xSemaphoreGive(s_lock);
        return ESP_ERR_INVALID_STATE;
    }
    if (s_update_lock && on) {
        xSemaphoreGive(s_lock);
        ESP_LOGW(TAG, "%s stays OFF during firmware update", s_desc[id].name);
        return ESP_ERR_INVALID_STATE;
    }
    if (on && s_desc[id].requires_ina && !s_mister_allowed) {
        xSemaphoreGive(s_lock);
        ESP_LOGW(TAG, "Mister stays OFF: INA219 was not detected");
        return ESP_ERR_INVALID_STATE;
    }
    if (on && id == OUTPUT_CIRCULATION2 && !s_circ2_allowed) {
        xSemaphoreGive(s_lock);
        ESP_LOGW(TAG, "Circ fan 2 stays OFF until marked installed");
        return ESP_ERR_INVALID_STATE;
    }
    if (on && id == OUTPUT_SPARE1 && !s_spare_allowed) {
        xSemaphoreGive(s_lock);
        ESP_LOGW(TAG, "Spare 1 stays OFF outside an explicit manual test");
        return ESP_ERR_INVALID_STATE;
    }
    if (on && id == OUTPUT_LED && !s_led_ready) {
        xSemaphoreGive(s_lock);
        return ESP_ERR_INVALID_STATE;
    }
    if (!s_manual && id == OUTPUT_INTAKE && !on && s_on[OUTPUT_MISTER]) {
        xSemaphoreGive(s_lock);
        ESP_LOGW(TAG, "Intake stays ON while the mister is running");
        return ESP_OK;
    }
    if (s_on[id] == on) {
        if (!s_manual && id == OUTPUT_MISTER && on && !s_on[OUTPUT_INTAKE]) {
            drive_pin(OUTPUT_INTAKE, true);
            ESP_LOGI(TAG, "INTAKE FAN ON with mister");
        }
        xSemaphoreGive(s_lock);
        return ESP_OK;
    }

    if (!s_manual && id == OUTPUT_MISTER && on && !s_on[OUTPUT_INTAKE]) {
        drive_pin(OUTPUT_INTAKE, true);
        ESP_LOGI(TAG, "INTAKE FAN ON with mister");
    }
    drive_pin(id, on);
    if (s_manual && on) {
        s_manual_deadline_us[id] = esp_timer_get_time() + ((int64_t)s_desc[id].timeout_ms * 1000);
    }
    if (!on) {
        s_manual_deadline_us[id] = 0;
    }
    xSemaphoreGive(s_lock);

    ESP_LOGI(TAG, "%s %s", s_desc[id].name, on ? "ON" : "OFF");
    return ESP_OK;
}

esp_err_t outputs_toggle(output_id_t id)
{
    return outputs_set(id, !outputs_is_on(id));
}

void outputs_set_led_percent(uint8_t percent)
{
    if (percent > 100) {
        percent = 100;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_update_lock) {
        percent = 0;
    }
    s_led_percent = percent;
    if (s_on[OUTPUT_LED]) {
        led_apply_duty(led_duty_for_percent(percent));
    }
    xSemaphoreGive(s_lock);
}

void outputs_all_off(output_stop_reason_t reason)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    drive_all_low();
    xSemaphoreGive(s_lock);
    ESP_LOGI(TAG, "All outputs OFF (%d)", (int)reason);
}

void outputs_set_update_lock(bool locked)
{
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_update_lock = locked;
    if (locked) {
        drive_all_low();
    }
    xSemaphoreGive(s_lock);
    ESP_LOGI(TAG, "Firmware update output lock %s", locked ? "ON" : "OFF");
}

void outputs_service(void)
{
    if (!s_manual) {
        return;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    const int64_t now = esp_timer_get_time();
    for (int i = 0; i < OUTPUT_COUNT; i++) {
        if (s_on[i] && s_manual_deadline_us[i] > 0 && now >= s_manual_deadline_us[i]) {
            drive_pin((output_id_t)i, false);
            s_manual_deadline_us[i] = 0;
            ESP_LOGW(TAG, "%s manual test timed out", s_desc[i].name);
        }
    }
    xSemaphoreGive(s_lock);
}

void outputs_get_status(output_status_t *out)
{
    if (out == NULL) {
        return;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    memcpy(out->on, s_on, sizeof(s_on));
    out->led_percent = s_led_percent;
    out->mister_allowed = s_mister_allowed;
    out->circ2_allowed = s_circ2_allowed;
    out->spare_allowed = s_spare_allowed;
    out->led_pwm_ready = s_led_ready;
    out->armed = s_armed;
    out->manual = s_manual;
    xSemaphoreGive(s_lock);
}

bool outputs_is_on(output_id_t id)
{
    if (id >= OUTPUT_COUNT) {
        return false;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    const bool on = s_on[id];
    xSemaphoreGive(s_lock);
    return on;
}

const char *outputs_name(output_id_t id)
{
    if (id >= OUTPUT_COUNT) {
        return "NONE";
    }
    return s_desc[id].name;
}

int outputs_gpio_number(output_id_t id)
{
    if (id >= OUTPUT_COUNT) {
        return -1;
    }
    return (int)s_desc[id].pin;
}

int outputs_pad_level(output_id_t id)
{
    if (id >= OUTPUT_COUNT) {
        return 0;
    }
    return gpio_get_level(s_desc[id].pin);
}
