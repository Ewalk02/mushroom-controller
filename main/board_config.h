#pragma once

#include "driver/gpio.h"

/*
 * Single wiring file for the fruiting-chamber hardware test.
 *
 * These are the physical connections on the Waveshare ESP32-P4-WIFI6.
 * Do not retarget them to a different Waveshare board's example.
 *
 * GPIO7 and GPIO8 are the board's only I2C bus. The 4-DSI-TOUCH-A GT911
 * touch controller, the panel backlight controller at 0x45, and the onboard
 * ES8311 codec share it with the SHT3X and INA219. The BSP hardcodes the
 * same two pins; app_main checks that this file still matches.
 *
 * The 4-DSI-TOUCH-A backlight is that I2C device, not a GPIO. GPIO26 is
 * therefore free for the internal circulation fan on this board. Do not copy a
 * Touch-LCD-4B pinout: that different product uses GPIO26 as LCD_BL_PWM.
 *
 * GPIO5 is the second circulation fan. That fan is not hooked up yet; the
 * MOSFET output is still part of the hardware test.
 */

#define BOARD_GPIO_MISTER           GPIO_NUM_2
#define BOARD_GPIO_LED              GPIO_NUM_3
#define BOARD_GPIO_INTAKE           GPIO_NUM_4
#define BOARD_GPIO_CIRCULATION2     GPIO_NUM_5
#define BOARD_GPIO_I2C_SDA          GPIO_NUM_7
#define BOARD_GPIO_I2C_SCL          GPIO_NUM_8
#define BOARD_GPIO_LIGHT            GPIO_NUM_20
/* Direct bright light peaked at 82% of the 12-bit span. That ADC count is 100%. */
#define BOARD_LIGHT_ADC_FULL_SCALE  3358
#define BOARD_GPIO_SPARE1           GPIO_NUM_21
#define BOARD_GPIO_CIRCULATION      GPIO_NUM_26

/* High-level MOSFET modules. ON is a high output. OFF is driven low. */
#define BOARD_OUTPUT_ON_LEVEL       1
#define BOARD_OUTPUT_OFF_LEVEL      0

#define BOARD_SHT3X_ADDR_7BIT       0x44
#define BOARD_INA219_ADDR_7BIT      0x40
/* Common INA219 breakout shunt. Current and power scale with this value. */
#define BOARD_INA219_SHUNT_OHM      0.1f

/* Devices that already sit on GPIO7/GPIO8. They are not chamber sensors. */
#define BOARD_I2C_ES8311_ADDR       0x18
#define BOARD_I2C_GT911_ADDR        0x5D
#define BOARD_I2C_GT911_ADDR_ALT    0x14
#define BOARD_I2C_BACKLIGHT_ADDR    0x45

#define BOARD_OUTPUT_TIMEOUT_MS     60000
#define BOARD_MISTER_TIMEOUT_MS     15000
#define BOARD_SENSOR_PERIOD_MS      1000

/* Below this, while the mister is commanded ON, the UI shows a caution.
 * A healthy mister draws about 400 mA. */
#define BOARD_MISTER_LOW_CURRENT_MA 100

#define BOARD_LED_PWM_HZ            5000
#define BOARD_LED_PWM_BITS          10
#define BOARD_LED_DEFAULT_PERCENT   100

#define BOARD_CONSOLE_BAUD          115200
