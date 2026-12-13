// SPDX-License-Identifier: MIT
// Derived from xiaozhi-esp32 (https://github.com/78/xiaozhi-esp32), main/boards/wk-esp32s3-dev/config.h.
// Copyright (c) 2025 Shenzhen Xinzhi Future Technology Co., Ltd.
// Copyright (c) 2025 Project Contributors
// Changes for Latiddo: Copyright (c) 2026 Latiddo (hola@latiddo.com), under the same MIT License.
#ifndef _BOARD_CONFIG_H_
#define _BOARD_CONFIG_H_

// Latiddo proto: ESP32-S3 N16R8 (16 MB flash, 8 MB PSRAM OPI).
// Derived from wk-esp32s3-dev (no motor control, simplex I2S), with a fixed
// ST7789 240x240 with its CS on GPIO 11 (0.6.9; the 7-pin modules without CS: GPIO_NUM_NC), SPI mode 3.

#include <driver/gpio.h>

#define AUDIO_INPUT_SAMPLE_RATE  16000
#define AUDIO_OUTPUT_SAMPLE_RATE 24000

// INMP441 microphone (L/R to GND = left slot)
#define AUDIO_I2S_MIC_GPIO_SCK  GPIO_NUM_42
#define AUDIO_I2S_MIC_GPIO_WS   GPIO_NUM_40
#define AUDIO_I2S_MIC_GPIO_DIN  GPIO_NUM_41

// MAX98357A amplifier
#define AUDIO_I2S_SPK_GPIO_DOUT GPIO_NUM_21
#define AUDIO_I2S_SPK_GPIO_BCLK GPIO_NUM_47
#define AUDIO_I2S_SPK_GPIO_LRCK GPIO_NUM_48

// Buttons (to GND) and LED
#define BOOT_BUTTON_GPIO        GPIO_NUM_0
#define VOLUME_UP_BUTTON_GPIO   GPIO_NUM_38
#define VOLUME_DOWN_BUTTON_GPIO GPIO_NUM_39
// One button or three: a setting of the portal since 0.6.11 (latiddo_tuning::Buttons, «Botones: 1 o 3»).
// 3: VOL+ and VOL- wired (buttons to GND), the menus as on latiddo-waveshare-154: VOL- (39) up,
// the main button accept, VOL+ (38) down. 1: the main button alone (a click down, a double accept).
#define BUILTIN_LED_GPIO        GPIO_NUM_14

// ST7789 240x240 (GND, VCC, SCL, SDA, RES, DC, BLK, CS): CS on GPIO 11 since 0.6.9; a 7-pin module
// without CS: GPIO_NUM_NC
#define DISPLAY_MOSI_PIN      GPIO_NUM_8
#define DISPLAY_CLK_PIN       GPIO_NUM_9
#define DISPLAY_DC_PIN        GPIO_NUM_12
#define DISPLAY_RST_PIN       GPIO_NUM_13
#define DISPLAY_CS_PIN        GPIO_NUM_11   // 0.6.9: the DIY display has its CS on GPIO 11 (was NC, floating)
#define DISPLAY_BACKLIGHT_PIN GPIO_NUM_10
#define DISPLAY_BACKLIGHT_OUTPUT_INVERT false

#define DISPLAY_WIDTH   240
#define DISPLAY_HEIGHT  240
#define DISPLAY_MIRROR_X false
#define DISPLAY_MIRROR_Y false
#define DISPLAY_SWAP_XY false
#define DISPLAY_INVERT_COLOR true
#define DISPLAY_RGB_ORDER LCD_RGB_ELEMENT_ORDER_RGB
#define DISPLAY_OFFSET_X 0
#define DISPLAY_OFFSET_Y 0
#define DISPLAY_SPI_MODE 3   // without CS the ST7789 needs SPI mode 3; with it, mode 3 works too

// Battery (portable version). 0 = cable only, as always: no battery reading, no power save.
// 1 = battery: level icon in the top bar and the Latiddo power save (latiddo-common/latiddo_power:
// dimmed screen and "sleepy" face after 60 s idle on battery, never powers off by itself, never
// dimmed during the Focus).
//   - LATIDDO_BATTERY_ADC_GPIO: battery + through a divider, 100 kOhm (battery + to the pin) and
//     100 kOhm (pin to GND), 100 nF from the pin to GND. ADC1 pins only (GPIO1-10): ADC2 does
//     not work with Wi-Fi.
//   - LATIDDO_BATTERY_DIVIDER: (R top + R bottom) / R bottom, 2.0 for 100k/100k.
//   - LATIDDO_BATTERY_CABLE_GPIO: optional, USB 5 V through 68 kOhm (5 V to the pin) and
//     100 kOhm (pin to GND), about 3.0 V: high = on cable (power save off). GPIO_NUM_NC = no such
//     pin: always treated as battery.
#define LATIDDO_BATTERY            0
#define LATIDDO_BATTERY_ADC_GPIO   GPIO_NUM_1
#define LATIDDO_BATTERY_DIVIDER    2.0f
#define LATIDDO_BATTERY_CABLE_GPIO GPIO_NUM_2

#endif // _BOARD_CONFIG_H_
