#include "sensors.h"
#include "light_cal.h"

#include <string.h>

#include "board_config.h"
#include "bsp/esp32_p4_platform.h"
#include "driver/i2c_master.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

static const char *TAG = "sensors";

#define SHT3X_CMD_SINGLE_SHOT_H 0x2400
#define SHT3X_CMD_STATUS        0xF32D
#define INA219_REG_CONFIG       0x00
#define INA219_REG_BUS_VOLTAGE  0x02
#define INA219_REG_POWER        0x03
#define INA219_REG_CURRENT      0x04
#define INA219_REG_CALIBRATION  0x05
#define INA219_CONFIG_32V       0x399F
#define INA260_REG_MANUF_ID     0xFE
#define INA260_REG_DIE_ID       0xFF
#define INA260_MANUF_TI         0x5449
#define INA260_DIE              0x2270
/* 100 uA per bit, about 3.2 A full scale with a 0.1 ohm shunt. */
#define INA219_CURRENT_LSB_A    0.0001f

static SemaphoreHandle_t s_lock;
static sensor_reading_t s_reading;
static i2c_master_dev_handle_t s_sht;
static i2c_master_dev_handle_t s_ina;
static adc_oneshot_unit_handle_t s_adc;
static adc_channel_t s_light_channel;
static int s_ina_failures;

static uint8_t crc8(const uint8_t *data, size_t len)
{
    uint8_t crc = 0xFF;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; bit++) {
            crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x31) : (uint8_t)(crc << 1);
        }
    }
    return crc;
}

static const char *i2c_name(uint8_t addr)
{
    switch (addr) {
    case BOARD_I2C_ES8311_ADDR:
        return "ES8311 codec (onboard)";
    case BOARD_I2C_GT911_ADDR:
    case BOARD_I2C_GT911_ADDR_ALT:
        return "GT911 touch (on the display)";
    case BOARD_I2C_BACKLIGHT_ADDR:
        return "display backlight (onboard bus)";
    case BOARD_SHT3X_ADDR_7BIT:
        return "possible SHT3X";
    case BOARD_INA219_ADDR_7BIT:
        return "possible INA219";
    default:
        return "unknown";
    }
}

static esp_err_t add_device(i2c_master_bus_handle_t bus, uint8_t addr, i2c_master_dev_handle_t *out)
{
    const i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = 100000,
    };
    return i2c_master_bus_add_device(bus, &cfg, out);
}

static esp_err_t read_reg16(i2c_master_dev_handle_t dev, uint8_t reg, uint16_t *value)
{
    uint8_t raw[2] = {0};
    esp_err_t err = i2c_master_transmit_receive(dev, &reg, 1, raw, sizeof(raw), 100);
    if (err != ESP_OK) {
        return err;
    }
    *value = (uint16_t)((raw[0] << 8) | raw[1]);
    return ESP_OK;
}

static esp_err_t write_reg16(i2c_master_dev_handle_t dev, uint8_t reg, uint16_t value)
{
    const uint8_t raw[3] = {reg, (uint8_t)(value >> 8), (uint8_t)(value & 0xFF)};
    return i2c_master_transmit(dev, raw, sizeof(raw), 100);
}

static uint16_t ina219_calibration(void)
{
    const float cal = 0.04096f / (INA219_CURRENT_LSB_A * BOARD_INA219_SHUNT_OHM);
    if (cal < 1.0f) {
        return 1;
    }
    if (cal > 65535.0f) {
        return 65535;
    }
    return (uint16_t)cal;
}

static bool ina219_configure(i2c_master_dev_handle_t dev)
{
    if (write_reg16(dev, INA219_REG_CONFIG, INA219_CONFIG_32V) != ESP_OK) {
        return false;
    }
    return write_reg16(dev, INA219_REG_CALIBRATION, ina219_calibration()) == ESP_OK;
}

static bool sht_status_ok(i2c_master_dev_handle_t dev)
{
    const uint8_t cmd[2] = {SHT3X_CMD_STATUS >> 8, SHT3X_CMD_STATUS & 0xFF};
    uint8_t raw[3] = {0};
    if (i2c_master_transmit_receive(dev, cmd, sizeof(cmd), raw, sizeof(raw), 100) != ESP_OK) {
        return false;
    }
    return crc8(raw, 2) == raw[2];
}

static void scan_bus(i2c_master_bus_handle_t bus)
{
    s_reading.scan_count = 0;
    ESP_LOGI(TAG, "I2C scan on GPIO%d/GPIO%d", (int)BOARD_GPIO_I2C_SDA, (int)BOARD_GPIO_I2C_SCL);
    for (uint8_t addr = 0x08; addr <= 0x77; addr++) {
        if (i2c_master_probe(bus, addr, 20) != ESP_OK) {
            continue;
        }
        ESP_LOGI(TAG, "  0x%02X  %s", addr, i2c_name(addr));
        if (s_reading.scan_count < (int)(sizeof(s_reading.scan_addrs))) {
            s_reading.scan_addrs[s_reading.scan_count++] = addr;
        }
    }
    if (s_reading.scan_count == 0) {
        ESP_LOGW(TAG, "I2C scan found no devices");
    }
}

static void init_light(void)
{
    adc_unit_t unit = ADC_UNIT_1;
    adc_channel_t channel = ADC_CHANNEL_0;
    esp_err_t err = adc_oneshot_io_to_channel((int)BOARD_GPIO_LIGHT, &unit, &channel);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "GPIO%d is not an ADC pin", (int)BOARD_GPIO_LIGHT);
        s_reading.light_present = false;
        return;
    }

    const adc_oneshot_unit_init_cfg_t unit_cfg = {
        .unit_id = unit,
        .clk_src = ADC_RTC_CLK_SRC_DEFAULT,
        .ulp_mode = ADC_ULP_MODE_DISABLE,
    };
    if (adc_oneshot_new_unit(&unit_cfg, &s_adc) != ESP_OK) {
        ESP_LOGE(TAG, "ADC unit init failed");
        s_reading.light_present = false;
        return;
    }

    const adc_oneshot_chan_cfg_t chan_cfg = {
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_12,
    };
    if (adc_oneshot_config_channel(s_adc, channel, &chan_cfg) != ESP_OK) {
        ESP_LOGE(TAG, "ADC channel config failed");
        s_reading.light_present = false;
        return;
    }

    s_light_channel = channel;
    s_reading.light_present = true;
    ESP_LOGI(TAG, "Light sensor GPIO%d -> ADC%d channel %d (12-bit, 12 dB atten)",
             (int)BOARD_GPIO_LIGHT, (int)unit + 1, (int)channel);
}

static bool sht_read(float *temp_c, float *rh)
{
    const uint8_t cmd[2] = {SHT3X_CMD_SINGLE_SHOT_H >> 8, SHT3X_CMD_SINGLE_SHOT_H & 0xFF};
    if (i2c_master_transmit(s_sht, cmd, sizeof(cmd), 100) != ESP_OK) {
        return false;
    }
    /* No clock stretching. The wait stays in the sensor task, not the UI. */
    vTaskDelay(pdMS_TO_TICKS(20));

    uint8_t raw[6] = {0};
    if (i2c_master_receive(s_sht, raw, sizeof(raw), 100) != ESP_OK) {
        return false;
    }
    if (crc8(&raw[0], 2) != raw[2] || crc8(&raw[3], 2) != raw[5]) {
        ESP_LOGW(TAG, "SHT3X CRC mismatch");
        return false;
    }

    const uint16_t raw_t = (uint16_t)((raw[0] << 8) | raw[1]);
    const uint16_t raw_h = (uint16_t)((raw[3] << 8) | raw[4]);
    *temp_c = -45.0f + (175.0f * (float)raw_t / 65535.0f);
    *rh = 100.0f * (float)raw_h / 65535.0f;
    return true;
}

static bool ina_read(float *volts, float *ma, float *mw)
{
    uint16_t voltage = 0;
    uint16_t current = 0;
    uint16_t power = 0;
    uint16_t calibration = 0;
    if (read_reg16(s_ina, INA219_REG_CALIBRATION, &calibration) != ESP_OK) {
        return false;
    }
    if (calibration != ina219_calibration() && !ina219_configure(s_ina)) {
        return false;
    }
    if (read_reg16(s_ina, INA219_REG_BUS_VOLTAGE, &voltage) != ESP_OK ||
        read_reg16(s_ina, INA219_REG_CURRENT, &current) != ESP_OK ||
        read_reg16(s_ina, INA219_REG_POWER, &power) != ESP_OK) {
        return false;
    }
    *volts = (float)(voltage >> 3) * 0.004f;
    *ma = (float)(int16_t)current * INA219_CURRENT_LSB_A * 1000.0f;
    *mw = (float)power * (INA219_CURRENT_LSB_A * 20.0f) * 1000.0f;
    return true;
}

static gpio_num_t s_bb_sda = BOARD_GPIO_I2C_SDA;
static gpio_num_t s_bb_scl = BOARD_GPIO_I2C_SCL;
static int s_bb_sda_low;
static int s_bb_scl_low;

static void i2c_bb_delay(void)
{
    esp_rom_delay_us(5);
}

static void i2c_bb_sample(void)
{
    if (gpio_get_level(s_bb_sda) == 0) {
        s_bb_sda_low++;
    }
    if (gpio_get_level(s_bb_scl) == 0) {
        s_bb_scl_low++;
    }
}

static void i2c_bb_release(gpio_num_t pin)
{
    gpio_set_level(pin, 1);
    i2c_bb_sample();
}

static void i2c_bb_low(gpio_num_t pin)
{
    gpio_set_level(pin, 0);
    i2c_bb_sample();
}

static void i2c_bb_start(void)
{
    i2c_bb_release(s_bb_sda);
    i2c_bb_release(s_bb_scl);
    i2c_bb_delay();
    i2c_bb_low(s_bb_sda);
    i2c_bb_delay();
    i2c_bb_low(s_bb_scl);
    i2c_bb_delay();
}

static void i2c_bb_stop(void)
{
    i2c_bb_low(s_bb_sda);
    i2c_bb_delay();
    i2c_bb_release(s_bb_scl);
    i2c_bb_delay();
    i2c_bb_release(s_bb_sda);
    i2c_bb_delay();
}

static bool i2c_bb_write_byte(uint8_t value)
{
    for (int bit = 7; bit >= 0; bit--) {
        if (value & (1U << bit)) {
            i2c_bb_release(s_bb_sda);
        } else {
            i2c_bb_low(s_bb_sda);
        }
        i2c_bb_delay();
        i2c_bb_release(s_bb_scl);
        i2c_bb_delay();
        i2c_bb_low(s_bb_scl);
        i2c_bb_delay();
    }
    i2c_bb_release(s_bb_sda);
    i2c_bb_delay();
    i2c_bb_release(s_bb_scl);
    i2c_bb_delay();
    const bool ack = gpio_get_level(s_bb_sda) == 0;
    i2c_bb_low(s_bb_scl);
    i2c_bb_delay();
    return ack;
}

static void bitbang_scan(gpio_num_t sda, gpio_num_t scl, const char *label)
{
    s_bb_sda = sda;
    s_bb_scl = scl;
    s_bb_sda_low = 0;
    s_bb_scl_low = 0;

    gpio_config_t od = {
        .pin_bit_mask = (1ULL << sda) | (1ULL << scl),
        .mode = GPIO_MODE_INPUT_OUTPUT_OD,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&od);
    i2c_bb_release(sda);
    i2c_bb_release(scl);
    vTaskDelay(pdMS_TO_TICKS(2));

    static const uint8_t expected[] = {
        BOARD_I2C_ES8311_ADDR,
        BOARD_INA219_ADDR_7BIT,
        BOARD_SHT3X_ADDR_7BIT,
        BOARD_I2C_BACKLIGHT_ADDR,
        BOARD_I2C_GT911_ADDR_ALT,
        BOARD_I2C_GT911_ADDR,
    };
    ESP_LOGI(TAG, "Bit-bang probe %s SDA GPIO%d SCL GPIO%d", label, (int)sda, (int)scl);
    for (size_t i = 0; i < sizeof(expected); i++) {
        const uint8_t addr = expected[i];
        i2c_bb_start();
        const bool ack = i2c_bb_write_byte((uint8_t)(addr << 1));
        i2c_bb_stop();
        ESP_LOGI(TAG, "  bitbang 0x%02X  %s  %s", addr, i2c_name(addr), ack ? "ACK" : "no ACK");
    }

    int found = 0;
    for (uint8_t addr = 0x08; addr <= 0x77; addr++) {
        i2c_bb_start();
        const bool ack = i2c_bb_write_byte((uint8_t)(addr << 1));
        i2c_bb_stop();
        if (ack) {
            ESP_LOGI(TAG, "  bitbang ACK 0x%02X  %s", addr, i2c_name(addr));
            found++;
        }
    }
    ESP_LOGI(TAG, "Bit-bang scan %s done: %d ACK, SDA low samples %d, SCL low samples %d",
             label, found, s_bb_sda_low, s_bb_scl_low);
}

static void log_pin_drive(gpio_num_t pin, const char *name)
{
    gpio_config_t od = {
        .pin_bit_mask = 1ULL << pin,
        .mode = GPIO_MODE_INPUT_OUTPUT_OD,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&od);
    gpio_set_level(pin, 1);
    vTaskDelay(pdMS_TO_TICKS(2));
    const int released = gpio_get_level(pin);
    gpio_set_level(pin, 0);
    vTaskDelay(pdMS_TO_TICKS(2));
    const int driven_low = gpio_get_level(pin);
    gpio_set_level(pin, 1);
    vTaskDelay(pdMS_TO_TICKS(2));
    const int released_again = gpio_get_level(pin);
    ESP_LOGI(TAG, "%s GPIO%d: released=%d driven_low=%d released_again=%d",
             name, (int)pin, released, driven_low, released_again);
}

void sensors_check_bus(void)
{
    log_pin_drive(BOARD_GPIO_I2C_SDA, "SDA");
    log_pin_drive(BOARD_GPIO_I2C_SCL, "SCL");
    bitbang_scan(BOARD_GPIO_I2C_SDA, BOARD_GPIO_I2C_SCL, "normal");
    bitbang_scan(BOARD_GPIO_I2C_SCL, BOARD_GPIO_I2C_SDA, "swapped");

    if (bsp_i2c_init() != ESP_OK) {
        ESP_LOGE(TAG, "I2C bus init failed");
        return;
    }
    i2c_master_bus_handle_t bus = bsp_i2c_get_handle();
    if (bus == NULL) {
        ESP_LOGE(TAG, "I2C bus handle is missing");
        return;
    }

    ESP_LOGI(TAG, "I2C levels after init: SDA=%d SCL=%d",
             gpio_get_level(BOARD_GPIO_I2C_SDA), gpio_get_level(BOARD_GPIO_I2C_SCL));
    const esp_err_t reset_err = i2c_master_bus_reset(bus);
    ESP_LOGI(TAG, "I2C bus reset: %s", esp_err_to_name(reset_err));

    static const uint8_t expected[] = {
        BOARD_I2C_ES8311_ADDR,
        BOARD_INA219_ADDR_7BIT,
        BOARD_SHT3X_ADDR_7BIT,
        BOARD_I2C_BACKLIGHT_ADDR,
        BOARD_I2C_GT911_ADDR_ALT,
        BOARD_I2C_GT911_ADDR,
    };
    int found = 0;
    ESP_LOGI(TAG, "I2C probe of expected addresses on GPIO%d/GPIO%d",
             (int)BOARD_GPIO_I2C_SDA, (int)BOARD_GPIO_I2C_SCL);
    for (size_t i = 0; i < sizeof(expected); i++) {
        const uint8_t addr = expected[i];
        const esp_err_t err = i2c_master_probe(bus, addr, 50);
        if (err == ESP_OK) {
            ESP_LOGI(TAG, "  ACK  0x%02X  %s", addr, i2c_name(addr));
            found++;
        } else {
            ESP_LOGW(TAG, "  0x%02X  %s  %s", addr, i2c_name(addr), esp_err_to_name(err));
        }
    }
    int acks = 0;
    int timeouts = 0;
    int nacks = 0;
    ESP_LOGI(TAG, "I2C scan 0x08-0x77");
    for (uint8_t addr = 0x08; addr <= 0x77; addr++) {
        const esp_err_t err = i2c_master_probe(bus, addr, 20);
        if (err == ESP_OK) {
            ESP_LOGI(TAG, "  ACK  0x%02X  %s", addr, i2c_name(addr));
            acks++;
        } else if (err == ESP_ERR_TIMEOUT) {
            timeouts++;
        } else {
            nacks++;
        }
    }
    ESP_LOGI(TAG, "I2C scan done: %d ACK, %d NACK, %d timeout (expected-address hits %d)",
             acks, nacks, timeouts, found);
    if (acks == 0 && timeouts > 0 && nacks == 0) {
        ESP_LOGW(TAG, "Every address timed out. The bus is not completing transactions.");
    } else if (acks == 0) {
        ESP_LOGW(TAG, "No I2C device acknowledged");
    }
}

void sensors_try_sht3x(void)
{
    if (bsp_i2c_init() != ESP_OK) {
        ESP_LOGE(TAG, "SHT3X read skipped: I2C init failed");
        return;
    }
    i2c_master_bus_handle_t bus = bsp_i2c_get_handle();
    if (bus == NULL) {
        ESP_LOGE(TAG, "SHT3X read skipped: no I2C bus");
        return;
    }

    const esp_err_t probe = i2c_master_probe(bus, BOARD_SHT3X_ADDR_7BIT, 50);
    ESP_LOGI(TAG, "SHT3X probe at 0x%02X: %s", BOARD_SHT3X_ADDR_7BIT, esp_err_to_name(probe));
    if (probe != ESP_OK) {
        ESP_LOGW(TAG, "SHT3X did not acknowledge");
        return;
    }

    i2c_master_dev_handle_t dev = NULL;
    if (add_device(bus, BOARD_SHT3X_ADDR_7BIT, &dev) != ESP_OK) {
        ESP_LOGE(TAG, "SHT3X device add failed");
        return;
    }

    const uint8_t status_cmd[2] = {SHT3X_CMD_STATUS >> 8, SHT3X_CMD_STATUS & 0xFF};
    uint8_t status_raw[3] = {0};
    const esp_err_t status_err = i2c_master_transmit_receive(dev, status_cmd, sizeof(status_cmd),
                                                             status_raw, sizeof(status_raw), 100);
    if (status_err != ESP_OK) {
        ESP_LOGW(TAG, "SHT3X status read failed: %s", esp_err_to_name(status_err));
    } else if (crc8(status_raw, 2) != status_raw[2]) {
        ESP_LOGW(TAG, "SHT3X status CRC mismatch: %02X %02X %02X",
                 status_raw[0], status_raw[1], status_raw[2]);
    } else {
        ESP_LOGI(TAG, "SHT3X status 0x%02X%02X", status_raw[0], status_raw[1]);
    }

    const uint8_t meas_cmd[2] = {SHT3X_CMD_SINGLE_SHOT_H >> 8, SHT3X_CMD_SINGLE_SHOT_H & 0xFF};
    const esp_err_t meas_err = i2c_master_transmit(dev, meas_cmd, sizeof(meas_cmd), 100);
    if (meas_err != ESP_OK) {
        ESP_LOGW(TAG, "SHT3X measurement command failed: %s", esp_err_to_name(meas_err));
        i2c_master_bus_rm_device(dev);
        return;
    }
    vTaskDelay(pdMS_TO_TICKS(20));

    uint8_t raw[6] = {0};
    const esp_err_t read_err = i2c_master_receive(dev, raw, sizeof(raw), 100);
    i2c_master_bus_rm_device(dev);
    if (read_err != ESP_OK) {
        ESP_LOGW(TAG, "SHT3X measurement read failed: %s", esp_err_to_name(read_err));
        return;
    }
    ESP_LOGI(TAG, "SHT3X raw %02X %02X %02X  %02X %02X %02X",
             raw[0], raw[1], raw[2], raw[3], raw[4], raw[5]);
    if (crc8(&raw[0], 2) != raw[2] || crc8(&raw[3], 2) != raw[5]) {
        ESP_LOGW(TAG, "SHT3X measurement CRC mismatch");
        return;
    }

    const uint16_t raw_t = (uint16_t)((raw[0] << 8) | raw[1]);
    const uint16_t raw_h = (uint16_t)((raw[3] << 8) | raw[4]);
    const float temp_c = -45.0f + (175.0f * (float)raw_t / 65535.0f);
    const float rh = 100.0f * (float)raw_h / 65535.0f;
    ESP_LOGI(TAG, "SHT3X reading  %.2f F  %.1f %%RH", sensors_c_to_f(temp_c), rh);
}

static void talk_ina_at(i2c_master_bus_handle_t bus, uint8_t addr)
{
    if (i2c_master_probe(bus, addr, 50) != ESP_OK) {
        return;
    }

    i2c_master_dev_handle_t dev = NULL;
    if (add_device(bus, addr, &dev) != ESP_OK) {
        ESP_LOGW(TAG, "INA probe ACK at 0x%02X, but the device handle failed", addr);
        return;
    }

    uint16_t config = 0;
    uint16_t bus_raw = 0;
    uint16_t shunt_raw = 0;
    uint16_t manuf = 0;
    uint16_t die = 0;
    const esp_err_t config_err = read_reg16(dev, 0x00, &config);
    const esp_err_t shunt_err = read_reg16(dev, 0x01, &shunt_raw);
    const esp_err_t bus_err = read_reg16(dev, 0x02, &bus_raw);
    const esp_err_t manuf_err = read_reg16(dev, 0xFE, &manuf);
    const esp_err_t die_err = read_reg16(dev, 0xFF, &die);
    i2c_master_bus_rm_device(dev);

    ESP_LOGI(TAG, "Device at 0x%02X: config %s 0x%04X, shunt %s 0x%04X, bus %s 0x%04X",
             addr,
             esp_err_to_name(config_err), config,
             esp_err_to_name(shunt_err), shunt_raw,
             esp_err_to_name(bus_err), bus_raw);
    ESP_LOGI(TAG, "Device at 0x%02X: manuf %s 0x%04X, die %s 0x%04X",
             addr, esp_err_to_name(manuf_err), manuf, esp_err_to_name(die_err), die);

    if (manuf_err == ESP_OK && die_err == ESP_OK && manuf == 0x5449 && die == 0x2270) {
        ESP_LOGI(TAG, "0x%02X identifies as INA260", addr);
        return;
    }
    if (config_err == ESP_OK && bus_err == ESP_OK) {
        const float volts = (float)(bus_raw >> 3) * 0.004f;
        ESP_LOGI(TAG, "0x%02X looks like INA219, bus voltage %.3f V", addr, volts);
    }
}

void sensors_talk_i2c(void)
{
    if (bsp_i2c_init() != ESP_OK) {
        ESP_LOGE(TAG, "I2C talk skipped: bus init failed");
        return;
    }
    i2c_master_bus_handle_t bus = bsp_i2c_get_handle();
    if (bus == NULL) {
        ESP_LOGE(TAG, "I2C talk skipped: no bus handle");
        return;
    }

    ESP_LOGI(TAG, "Talking to I2C devices on GPIO%d/GPIO%d",
             (int)BOARD_GPIO_I2C_SDA, (int)BOARD_GPIO_I2C_SCL);

    if (i2c_master_probe(bus, BOARD_I2C_ES8311_ADDR, 50) == ESP_OK) {
        i2c_master_dev_handle_t codec = NULL;
        if (add_device(bus, BOARD_I2C_ES8311_ADDR, &codec) == ESP_OK) {
            const uint8_t id_reg = 0xFD;
            uint8_t id[2] = {0};
            const esp_err_t err = i2c_master_transmit_receive(codec, &id_reg, 1, id, sizeof(id), 100);
            i2c_master_bus_rm_device(codec);
            if (err == ESP_OK) {
                ESP_LOGI(TAG, "ES8311 at 0x18 chip ID %02X %02X", id[0], id[1]);
            } else {
                ESP_LOGW(TAG, "ES8311 at 0x18 ACK, ID read failed: %s", esp_err_to_name(err));
            }
        }
    } else {
        ESP_LOGW(TAG, "ES8311 at 0x18 did not acknowledge");
    }

    int ina_hits = 0;
    ESP_LOGI(TAG, "Looking for INA219/INA260 at 0x40-0x4F");
    for (uint8_t addr = 0x40; addr <= 0x4F; addr++) {
        if (i2c_master_probe(bus, addr, 50) == ESP_OK) {
            ina_hits++;
            talk_ina_at(bus, addr);
        }
    }
    if (ina_hits == 0) {
        ESP_LOGW(TAG, "No INA219 or INA260 acknowledged at 0x40-0x4F");
    }

    if (i2c_master_probe(bus, BOARD_SHT3X_ADDR_7BIT, 50) == ESP_OK) {
        ESP_LOGI(TAG, "SHT3X at 0x44 acknowledged");
    } else {
        ESP_LOGW(TAG, "SHT3X at 0x44 did not acknowledge");
    }

    static const uint8_t panel_addrs[] = {
        BOARD_I2C_BACKLIGHT_ADDR,
        BOARD_I2C_GT911_ADDR_ALT,
        BOARD_I2C_GT911_ADDR,
    };
    for (size_t i = 0; i < sizeof(panel_addrs); i++) {
        const uint8_t addr = panel_addrs[i];
        if (i2c_master_probe(bus, addr, 50) == ESP_OK) {
            ESP_LOGI(TAG, "Panel device ACK at 0x%02X  %s", addr, i2c_name(addr));
        } else {
            ESP_LOGW(TAG, "Panel device 0x%02X  %s  no ACK", addr, i2c_name(addr));
        }
    }
}

void sensors_init(void)
{
    memset(&s_reading, 0, sizeof(s_reading));
    s_lock = xSemaphoreCreateMutex();
    if (s_lock == NULL) {
        ESP_LOGE(TAG, "No memory for sensor lock");
        return;
    }

    if (bsp_i2c_init() != ESP_OK) {
        ESP_LOGE(TAG, "I2C init failed; SHT3X and INA219 will show NOT DETECTED");
    }

    i2c_master_bus_handle_t bus = bsp_i2c_get_handle();
    if (bus == NULL) {
        ESP_LOGE(TAG, "No I2C bus handle");
    } else {
        scan_bus(bus);

        if (add_device(bus, BOARD_SHT3X_ADDR_7BIT, &s_sht) == ESP_OK && sht_status_ok(s_sht)) {
            s_reading.sht_present = true;
            ESP_LOGI(TAG, "SHT3X detected at 0x%02X", BOARD_SHT3X_ADDR_7BIT);
        } else {
            s_sht = NULL;
            ESP_LOGW(TAG, "SHT3X NOT DETECTED at 0x%02X", BOARD_SHT3X_ADDR_7BIT);
        }

        uint16_t manuf = 0;
        uint16_t die = 0;
        uint16_t config = 0;
        bool ina_ok = false;
        if (add_device(bus, BOARD_INA219_ADDR_7BIT, &s_ina) == ESP_OK &&
            read_reg16(s_ina, INA219_REG_CONFIG, &config) == ESP_OK) {
            const bool ina260 = read_reg16(s_ina, INA260_REG_MANUF_ID, &manuf) == ESP_OK &&
                                read_reg16(s_ina, INA260_REG_DIE_ID, &die) == ESP_OK &&
                                manuf == INA260_MANUF_TI && die == INA260_DIE;
            if (!ina260 && ina219_configure(s_ina)) {
                ina_ok = true;
            }
        }
        if (ina_ok) {
            s_reading.ina_present = true;
            ESP_LOGI(TAG, "INA219 detected at 0x%02X (config 0x%04X, shunt %.2f ohm, cal %u)",
                     BOARD_INA219_ADDR_7BIT, config, (double)BOARD_INA219_SHUNT_OHM,
                     (unsigned)ina219_calibration());
        } else {
            ESP_LOGW(TAG, "INA219 NOT DETECTED at 0x%02X", BOARD_INA219_ADDR_7BIT);
            s_ina = NULL;
            s_reading.ina_present = false;
        }
    }

    init_light();
    if (!s_reading.light_present) {
        ESP_LOGW(TAG, "Light sensor NOT DETECTED");
    }
}

void sensors_poll(void)
{
    float temp_c = 0.0f;
    float rh = 0.0f;
    bool sht_valid = false;
    if (s_reading.sht_present && s_sht != NULL) {
        sht_valid = sht_read(&temp_c, &rh);
        if (!sht_valid) {
            ESP_LOGW(TAG, "SHT3X read failed");
        }
    }

    float volts = 0.0f;
    float ma = 0.0f;
    float mw = 0.0f;
    bool ina_valid = false;
    bool ina_present = s_reading.ina_present;
    if (ina_present && s_ina != NULL) {
        ina_valid = ina_read(&volts, &ma, &mw);
        if (!ina_valid) {
            ina_valid = ina_read(&volts, &ma, &mw);
        }
        if (ina_valid) {
            s_ina_failures = 0;
        } else if (++s_ina_failures >= 2) {
            ina_present = false;
            ESP_LOGE(TAG, "INA219 stopped responding; mister must stay OFF");
        }
    }

    int raw = 0;
    int percent = 0;
    bool light_ok = false;
    if (s_reading.light_present && s_adc != NULL) {
        int sum = 0;
        int samples = 0;
        for (int i = 0; i < 8; i++) {
            int value = 0;
            if (adc_oneshot_read(s_adc, s_light_channel, &value) == ESP_OK) {
                sum += value;
                samples++;
            }
        }
        if (samples > 0) {
            raw = sum / samples;
            if (raw < 0) {
                raw = 0;
            }
            if (raw > 4095) {
                raw = 4095;
            }
            raw = light_cal_clamp_raw(raw);
            percent = light_cal_raw_to_percent(raw);
            light_ok = true;
        }
    }

    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_reading.sht_valid = sht_valid;
    if (sht_valid) {
        s_reading.temperature_c = temp_c;
        s_reading.humidity_rh = rh;
    }
    s_reading.ina_present = ina_present;
    s_reading.ina_valid = ina_valid;
    if (ina_valid) {
        s_reading.bus_voltage_v = volts;
        s_reading.current_ma = ma;
        s_reading.power_mw = mw;
    }
    if (light_ok) {
        s_reading.light_raw = raw;
        s_reading.light_percent = percent;
    }
    xSemaphoreGive(s_lock);

    if (sht_valid) {
        ESP_LOGI(TAG, "SHT3X  %.1f F  %.1f %%RH", sensors_c_to_f(temp_c), rh);
    }
    if (ina_valid) {
        ESP_LOGI(TAG, "INA219  %.2f V  %.0f mA  %.0f mW", volts, ma, mw);
    }
    if (light_ok) {
        ESP_LOGI(TAG, "Light  ADC %d  %d%% relative (not lux)", raw, percent);
    }
}

void sensors_get(sensor_reading_t *out)
{
    if (out == NULL || s_lock == NULL) {
        if (out != NULL) {
            memset(out, 0, sizeof(*out));
        }
        return;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    *out = s_reading;
    xSemaphoreGive(s_lock);
}

bool sensors_ina_present(void)
{
    if (s_lock == NULL) {
        return false;
    }
    xSemaphoreTake(s_lock, portMAX_DELAY);
    const bool present = s_reading.ina_present;
    xSemaphoreGive(s_lock);
    return present;
}
