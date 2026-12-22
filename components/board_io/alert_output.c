/* Feature 002 output driver. The speaker on ALERT_SPEAKER_GPIO is passive (two-wire, series resistor,
 * D-013), so "on" means a square-wave tone from LEDC timer 1 / channel 1 (timer 0 / channel 0 drive the
 * camera XCLK). The LED is a plain GPIO. Neither call waits. */
#include "alert_output.h"

#include "board_pins.h"
#include "bringup_config.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "sdkconfig.h"

static bool s_ready;
static bool s_buzzer = false;
static bool s_led = false;

esp_err_t alert_output_init(void)
{
    const ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_8_BIT,
        .timer_num = LEDC_TIMER_1,
        .freq_hz = ALERT_TONE_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    esp_err_t err = ledc_timer_config(&timer);
    if (err != ESP_OK) {
        return err;
    }
    const ledc_channel_config_t channel = {
        .gpio_num = ALERT_SPEAKER_GPIO,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_1,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = LEDC_TIMER_1,
        .duty = 0,
        .hpoint = 0,
    };
    err = ledc_channel_config(&channel);
    if (err != ESP_OK) {
        return err;
    }
    err = gpio_reset_pin(ALERT_LED_GPIO);
    if (err == ESP_OK) {
        err = gpio_set_direction(ALERT_LED_GPIO, GPIO_MODE_OUTPUT);
    }
    if (err == ESP_OK) {
        err = gpio_set_level(ALERT_LED_GPIO, !ALERT_LED_ON_LEVEL);
    }
    s_ready = err == ESP_OK;
    return err;
}

void alert_output_set(bool buzzer_on, bool led_on)
{
    if (!s_ready) {
        return;
    }
#if CONFIG_BRINGUP_SILENT_BENCH
    buzzer_on = false; /* bench at night: the state machine, its log and the LED run, the speaker stays off */
#endif
    if (buzzer_on != s_buzzer) {
        ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, buzzer_on ? ALERT_TONE_DUTY : 0U);
        ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1);
        s_buzzer = buzzer_on;
    }
    if (led_on != s_led) {
        gpio_set_level(ALERT_LED_GPIO, led_on ? ALERT_LED_ON_LEVEL : !ALERT_LED_ON_LEVEL);
        s_led = led_on;
    }
}
