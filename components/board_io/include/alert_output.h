#ifndef ALERT_OUTPUT_H
#define ALERT_OUTPUT_H

/* Feature 002: speaker and LED drivers for the alert patterns. Non-blocking: setting a level only
 * writes LEDC / GPIO registers. Pins and polarity come from board_pins.h (verified in T001/T002). */

#include <stdbool.h>

#include "esp_err.h"

esp_err_t alert_output_init(void);
/* Logical levels: buzzer_on plays the tone, led_on lights the LED (polarity mapped inside). */
void alert_output_set(bool buzzer_on, bool led_on);

#endif
