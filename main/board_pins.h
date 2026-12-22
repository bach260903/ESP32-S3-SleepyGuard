#pragma once

/* Empirically verified with the previous 240x240 firmware on this board.
 * These values are not claimed to be the vendor's official schematic.
 */
#define CAM_PIN_PWDN  (-1)
#define CAM_PIN_RESET (-1)
#define CAM_PIN_XCLK  15
#define CAM_PIN_SDA   4
#define CAM_PIN_SCL   5
#define CAM_PIN_D0    11
#define CAM_PIN_D1    9
#define CAM_PIN_D2    8
#define CAM_PIN_D3    10
#define CAM_PIN_D4    12
#define CAM_PIN_D5    18
#define CAM_PIN_D6    17
#define CAM_PIN_D7    16
#define CAM_PIN_VSYNC 6
#define CAM_PIN_HREF  7
#define CAM_PIN_PCLK  13

/* Feature 002 alert outputs. Candidates GPIO3 (LED + 200 ohm, high = on) and GPIO2 (two-wire speaker
 * through a series resistor of 200 ohm or more, passive: LEDC tone) from the bench tests of 2026-11-24
 * and spike 003; confirmed by the T001 probe with a human observer, see
 * reports/002-alert/01-pin-probe-check.md. GPIO3 is a strapping pin (JTAG source select). */
#define ALERT_LED_GPIO 3
#define ALERT_LED_ON_LEVEL 1
#define ALERT_SPEAKER_GPIO 2

/* Feature 007 (D-026): the BOOT button of the board, GPIO0 to GND, pull-up. GPIO0 is a strapping pin: it is
 * only read here, and holding the button while the board starts still means "download mode". */
#define BOOT_BUTTON_GPIO 0
#define BOOT_BUTTON_DOWN_LEVEL 0
