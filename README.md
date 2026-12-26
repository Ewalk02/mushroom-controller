# Mushroom Chamber — Hardware Test

Touchscreen test firmware for a fruiting chamber built on the **Waveshare ESP32-P4-WIFI6** and the **Waveshare 4-DSI-TOUCH-A** (480×800). It boots into a dark dashboard that turns one MOSFET output on at a time and shows the SHT3X, INA219, and photoresistor readings.

This is a hardware test, not the cultivation controller. Wi-Fi and the microSD slot are unused.

## Why this is an ESP-IDF project

Waveshare's current ESP32-P4-WIFI6 guide says Arduino support for the P4 is still limited and tells you to use ESP-IDF when the firmware has to be reliable. The combination that actually initializes this panel is the `waveshare/esp32_p4_platform` board package:

| Part | Device | How it is connected |
|---|---|---|
| LCD | ST7701S | 2-lane MIPI DSI, native 480×800, shown landscape as 800×480 |
| Touch | GT911 | I²C GPIO7/GPIO8, address `0x5D` or `0x14`. Reset and interrupt are not wired, so the driver polls. |
| Backlight | I²C controller | Address `0x45`, register `0x96`. Not a GPIO. |
| Graphics | LVGL 9 | Through Espressif `esp_lvgl_adapter`, pulled in by the BSP |

The BSP is the same package Waveshare documents for the ESP32-P4-Module-DEV-KIT example, and it is the package their ESP32-P4-WIFI6 examples use. On this board the shared I²C bus is GPIO7 (SDA) and GPIO8 (SCL), which matches the sensor wiring. The panel backlight pin in the BSP is unconnected (`GPIO_NUM_NC`), so GPIO26 stays available for the internal circulation fan. Do not copy a pinout from the ESP32-P4-WIFI6-Touch-LCD-4B: that is a different product and it uses GPIO26 for its own backlight PWM.

Color format is RGB565. The BSP reports 16 bits per pixel for this panel, and LVGL is set to the same depth.

An Arduino sketch would need Waveshare's offline `displays` library and a GFX port aimed at other panels. That path is not a dependable driver for this exact board and panel, so this project does not pretend otherwise.

## Toolchain

| Item | Version used here |
|---|---|
| ESP-IDF | **v6.0.1** is installed on this machine and is the version to build with. The BSP requires **v5.5.5 or newer**. v5.5.4 is installed too, but it is older than the BSP floor. |
| Target | `esp32p4` |
| Board package | `waveshare/esp32_p4_platform` `^2.0.2` |
| LVGL | `lvgl/lvgl` `>=9.3,<10` |
| Chip revision | This board is **v1.3**. The build targets revisions v1.0–v1.99 (`CONFIG_ESP32P4_SELECTS_REV_LESS_V3` and `CONFIG_ESP32P4_REV_MIN_100`). |
| Console | 115200 baud. The USB-C port is the USB Serial/JTAG console. |

Flash on the ESP32-P4-WIFI6 is 32 MB, with 32 MB of PSRAM in the package. PSRAM is required for the DSI frame buffers.

## Wiring the firmware expects

All of these are in `main/board_config.h`. That is the only place chamber GPIO numbers are defined.

| GPIO | Function | Idle level |
|---|---|---|
| 2 | Ultrasonic mister MOSFET | Low (OFF) |
| 3 | 24 V LED strip MOSFET, 5 kHz PWM | Duty 0 (OFF) |
| 4 | 24 V intake fan MOSFET | Low (OFF) |
| 5 | Second circulation fan MOSFET. The fan is not hooked up yet. | Low (OFF) |
| 7 | I²C SDA, shared with the display | — |
| 8 | I²C SCL, shared with the display | — |
| 20 | CdS divider, ADC1 | Input |
| 21 | Spare 1 MOSFET | Low (OFF) |
| 26 | Internal circulation fan MOSFET | Low (OFF) |

MOSFET modules are high-level trigger. The ESP32 pin only drives the module input. It must not carry 24 V load current. Tie the module ground to the ESP32 ground.

The display needs its own regulated 5 V feed (about 180 mA or more) in addition to the MIPI ribbon. USB power to the board does not replace that 5 V lead.

Expected sensor addresses, on the same bus as the touch controller and the backlight:

| Device | Address | Notes |
|---|---|---|
| INA219 | `0x40` | Mister supply monitor. Current assumes the common 0.1 Ω shunt. |
| SHT3X | `0x44` | Confirmed with the status command |
| ES8311 codec | `0x18` | Already on the board. Not a chamber sensor. |
| GT911 | `0x5D` or `0x14` | On the display |
| Backlight | `0x45` | On the display |

The CdS divider is `3.3 V → photoresistor → GPIO20 → 10 kΩ → GND`, with 0.1 µF from GPIO20 to GND. Brighter light is a higher ADC count.

Photoresistor calibration is compiled into `main/board_config.h` as `BOARD_LIGHT_ADC_FULL_SCALE` = **3358**. That count is the bright-light reading that previously displayed as 82% of the 12-bit span. There is no separate dark reference, lookup table, or earlier NVS calibration. The firmware still averages 8 samples, clamps the raw ADC to 0–4095, and converts with `percent = raw * 100 / 3358`, then clamps the percent at 100. The reading is relative brightness, not lux. Startup backs this calibration up to NVS and to `/sdcard/myco/config/calibration.json`. A missing or different stored value does not replace the compiled calibration.

## What the screen does

Landscape layout, 800×480:

- Six output buttons in two columns. Pressing one turns that output on and the others off. Pressing it again turns it off.
- **ALL OUTPUTS OFF** stays visible on the right side of the screen.
- LED brightness slider, 0–100%. The strip stays off until LED LIGHTS is turned on. Moving the slider while the LED is off only stores the value.
- SHT3X temperature in Fahrenheit and relative humidity, INA219 voltage / current / power, and the light ADC, refreshed about once a second.
- Last touch coordinate, so a press can be checked even before using a button. The landscape image is rotated so the mushroom logo sits above the screen, and touch is remapped to match.

Limits, also in `board_config.h`:

- Mister test: 15 seconds.
- Every other output test: 60 seconds.
- The mister cannot be turned on unless the INA219 was identified. If the INA219 stops answering, the mister is forced off.
- A mister current under 100 mA, while the mister is commanded ON, is shown as a caution. A healthy mister draws about 400 mA. Low current can be low water, a dry transducer, or wiring. It is not treated as proof of low water.
- A reset does not turn anything back on.

Only one of the six outputs is active at a time. There is no combined mister-plus-blower button in this test. Those two loads can be checked separately. Do not leave the mister running without water and without a plan for fresh air; the 15 second cap is only a firmware limit, not a substitute for that.

## Boot and MOSFET safety

The six gates are driven low as the first action in `app_main`, before the panel, touch controller, or sensors are initialized. Display init does not touch those GPIOs. Buttons stay disarmed until the screen has been created, so a failure during display setup cannot energize a load. Nothing in flash is used to restore an output after reset.

Firmware cannot guarantee the pin level from the moment of reset until that first GPIO write. ESP32-P4 pins come out of reset as inputs. A high-level MOSFET module can glitch if its input floats. If the module does not already pull its input down, add a pulldown (10 kΩ to 100 kΩ) from each MOSFET input to ground. The reliable way to kill every load is to remove 24 V power. The on-screen **ALL OUTPUTS OFF** button, the timeouts, and the reset button are the firmware controls.

The task watchdog (10 s, panic) and the interrupt watchdog are enabled. A watchdog reset reboots the chip, and the next boot drives the outputs off again. It does not resume a test.

## Build, flash, and monitor

The first build downloads the BSP, LVGL, and the ST7701 / GT911 drivers. It needs a network connection.

ESP-IDF's linker-script step splits a project path on spaces. This folder is named `Mushroom Controller`, so build from a copy whose path has no spaces:

```bash
source "$HOME/.espressif/v6.0.1/esp-idf/export.sh"
rsync -a --exclude build "/home/surfacepro/Mushroom Controller/" "$HOME/mushroom-chamber/"
cd "$HOME/mushroom-chamber"
idf.py set-target esp32p4
idf.py build
idf.py -p /dev/ttyACM0 flash monitor
```

Use the port that appears when the board is plugged in (`/dev/ttyACM0` or `/dev/ttyUSB0`). Leave the serial monitor with `Ctrl+]`.

If `idf.py set-target` has already been run in that copy, later builds are:

```bash
rsync -a --exclude build "/home/surfacepro/Mushroom Controller/" "$HOME/mushroom-chamber/"
cd "$HOME/mushroom-chamber"
idf.py build
idf.py -p /dev/ttyACM0 flash monitor
```

Hold **BOOT**, tap **RST**, and release **BOOT** if the ROM does not enter download mode on its own.

### Other machines

Install [ESP-IDF v5.5.5 or newer](https://docs.espressif.com/projects/esp-idf/en/latest/esp32p4/get-started/) (v6.0.1 matches this tree). The VS Code ESP-IDF extension works: set the target to `esp32p4`, then Build, Flash, and Monitor. Select the 4-DSI-TOUCH-A only if you regenerate `sdkconfig`; `sdkconfig.defaults` already selects it.

### Chip revision

`esptool` on this board reports **ESP32-P4 revision v1.3**. The firmware is built for that generation. ESP-IDF will refuse to flash it onto a v3.x chip, and the other way around.

A v3.0 or v3.1 board needs the other profile. Delete `sdkconfig`, then in `sdkconfig.defaults` turn off `CONFIG_ESP32P4_SELECTS_REV_LESS_V3` and set `CONFIG_ESP32P4_REV_MIN_300=y`. Run `idf.py fullclean` and `idf.py set-target esp32p4` before building again.

Do not bypass the revision check with `--force`.

## Testing each output

Start with the 24 V supply off for the first boot. Confirm the screen and the serial log, then turn 24 V on while every button still says OFF and confirm nothing runs.

1. **MISTER (GPIO2).** INA219 must be detected or the button says BLOCKED and the pin stays low. Press once. Only the mister runs, the button turns green, and the banner counts down from 15 s. Press again to turn it off. Watch INA219 current. A value near 0 mA is a caution, not a water-level measurement.
2. **LED LIGHTS (GPIO3).** Set the slider, then press the button. The strip should follow the slider. 0% is electrically off. Press again for off. Changing the slider while the button says OFF must not light the strip.
3. **INTAKE FAN (GPIO4).** Press it and confirm the mister (or whichever load was on) drops out. Only the intake fan runs. Press again for off.
4. **CIRCULATION FAN (GPIO26).** Same exclusive on/off test. 60 s timeout. This is the internal circulation fan.
5. **CIRC FAN 2 (GPIO5).** Same test. The second circulation fan is not hooked up yet, so the MOSFET can be checked without a load.
6. **SPARE 1 (GPIO21).** Same test.
7. **ALL OUTPUTS OFF.** Turns off whatever is running, including the LED PWM.
8. Leave one non-mister output on and wait. It must drop out at 60 s with TIMEOUT on that button. The mister must drop out at 15 s.
9. Press RST. After reboot every output must still be off. The firmware must not resume the previous test.

Touch coordinates update at the bottom of the screen while a finger is down, and the serial log prints `Touch x, y` as the finger moves.

## Serial log

115200 baud. A normal boot logs the six GPIO numbers, an I²C scan, and either a detection line or `NOT DETECTED` for the SHT3X, INA219, and light sensor. SHT3X temperature is logged in Fahrenheit. Addresses `0x18`, `0x45`, and `0x5D`/`0x14` belong to the codec, backlight, and touch controller. They are not extra chamber sensors.

## Troubleshooting

### Blank screen

- The panel's 5 V lead is connected and can supply at least 180 mA. The ribbon alone is not enough.
- The MIPI ribbon is fully seated in the board's DISPLAY connector, contacts down as the connector requires.
- The log gets past `Starting 4-DSI-TOUCH-A`. If it reboots before that with a chip-revision error, use the revision section above.
- The log does not say `Backlight I2C write to 0x45 failed`. If it does, the I²C bus or the panel's 5 V is not there. The scan should still list `0x45` when the panel is powered.
- `sdkconfig` still has `CONFIG_BSP_LCD_TYPE_480_800_4_INCH_A=y`. The default in the BSP is the 10.1 inch panel. `sdkconfig.defaults` overrides that on a fresh `set-target`. An old `sdkconfig` from another example will not.

### Touch does nothing

- The same 5 V supply has to be up. The GT911 is on the panel.
- The log should contain `Touch 0x5d found` or `Touch 0x14 found` from the BSP. If the scan has neither address, the panel is unpowered or GPIO7/GPIO8 are not the bus that reaches the display.
- A finger on the glass should change the `Touch x, y` line. If the log shows touches but the buttons do not move, say so; the GT911 axes may need a mirror. In `main/app_main.c`, the `touch_flags` passed to `bsp_display_start_with_config()` are `swap_xy`, `mirror_x`, and `mirror_y`. Change one at a time.
- Do not start a second I²C driver on GPIO7/GPIO8. The BSP already owns that bus. This firmware adds the SHT3X and INA219 to `bsp_i2c_get_handle()`.

### A sensor says NOT DETECTED

- SHT3X and INA219 use 3.3 V, not 5 V, and they share ground with the board.
- SDA is GPIO7 and SCL is GPIO8. The board already has pull-ups on that bus.
- INA219 must be at `0x40`. The firmware programs its calibration for a 0.1 Ω shunt. A different shunt makes the current and power readings scale wrong. Bus voltage does not depend on that shunt.
- SHT3X must be at `0x44` (ADDR pin low). The status read has to succeed.
- The light row is the ADC on GPIO20, not an I²C device. `NOT DETECTED` there means the ADC channel did not initialize. A reading of 0 or 4095 with the sensor connected usually means the divider is open or shorted, not that the ADC is missing.
- The screen keeps running if a sensor is missing. That row stays `NOT DETECTED`.

### An output does not switch the load

- 24 V is on, the MOSFET input is the GPIO in the table, and the grounds are common.
- The button is green and the banner is counting. A gray OFF button means the pin was not asked to go high.
- MISTER stays red and says BLOCKED until the INA219 is detected.
- LED at 0% is off even when the button says ON 0%. Raise the slider.
- The module is high-level trigger. A low GPIO is off.

## Project layout

```
CMakeLists.txt              ESP-IDF project
sdkconfig.defaults          P4 target, 32 MB flash, PSRAM, 4-DSI-TOUCH-A, LVGL
partitions.csv              Dual 8 MB OTA application slots
OTA_UPDATE.md               GitHub release, signing, USB migration, and rollback
main/board_config.h         All chamber GPIO numbers, addresses, and timeouts
main/outputs.c              MOSFET and LED PWM control, one output at a time
main/sensors.c              I²C scan, SHT3X, INA219, GPIO20 ADC
main/ui.c                   LVGL dashboard
main/safety.c               Timeouts and task watchdog
main/app_main.c             Boot order
```

## Build status

Compiled with ESP-IDF v6.0.1 for `esp32p4` chip revision v1.3. The image is `mushroom_chamber_hwtest.bin`, 851,904 bytes (`0xcffc0`), inside an 8 MB application partition. The build used `waveshare/esp32_p4_platform` 2.1.0, LVGL 9.6.1, and `espressif/esp_lcd_st7701` 2.0.3. It was run from a copy of this tree at a path without spaces, because a direct build in `Mushroom Controller` stops in Ninja with a split path.

Firmware updates are documented in `OTA_UPDATE.md`. The first OTA-capable image must be flashed over USB with the new partition table. Do not erase the chip if Wi-Fi, grow state, and the GPIO20 photoresistor calibration (`BOARD_LIGHT_ADC_FULL_SCALE` = 3358) must be kept.

`sdkconfig`, `build/`, `managed_components/`, and `dependencies.lock` are generated. They are not source.
