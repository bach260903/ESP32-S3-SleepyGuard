/* Feature 002 T001: bounded bench probe of the alert output candidates.
 * LED candidate GPIO3 (on/off levels), speaker candidate GPIO2 (passive, 2 kHz LEDC tone through the
 * series resistor of D-013). Each step is logged so a human observer can match light/sound to lines.
 * Enabled only by CONFIG_BRINGUP_PIN_PROBE; the normal application never runs this file. */
#include "sdkconfig.h"

#if CONFIG_BRINGUP_PIN_PROBE

#include <stdint.h>

#include "driver/gpio.h"
#include "driver/ledc.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define PROBE_LED_GPIO 3
#define PROBE_SPEAKER_GPIO 2
#define PROBE_TONE_HZ 2000U
#define PROBE_ROUNDS 3
#define PROBE_LED_HOLD_MS 2000U
#define PROBE_BEEPS 3
#define PROBE_BEEP_ON_MS 300U
#define PROBE_BEEP_OFF_MS 700U
#define PROBE_ROUND_GAP_MS 3000U

static const char *TAG = "pin_probe";
static int64_t s_t0_us;

static unsigned elapsed_ms(void)
{
    return (unsigned)((esp_timer_get_time() - s_t0_us) / 1000);
}

static void log_step(int gpio, int level, const char *candidate)
{
    ESP_LOGI(TAG, "PIN_PROBE gpio=%d level=%d elapsed_ms=%u candidate=%s", gpio, level, elapsed_ms(), candidate);
}

static void speaker_init(void)
{
    const ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_8_BIT,
        .timer_num = LEDC_TIMER_1, /* timer 0 / channel 0 drive the camera XCLK */
        .freq_hz = PROBE_TONE_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&timer));
    const ledc_channel_config_t channel = {
        .gpio_num = PROBE_SPEAKER_GPIO,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_1,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = LEDC_TIMER_1,
        .duty = 0,
        .hpoint = 0,
    };
    ESP_ERROR_CHECK(ledc_channel_config(&channel));
}

static void speaker_set(int on)
{
    ESP_ERROR_CHECK(ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, on ? 128U : 0U));
    ESP_ERROR_CHECK(ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1));
}

void pin_probe_run(void)
{
    s_t0_us = esp_timer_get_time();
    ESP_LOGI(TAG, "PIN_PROBE start rounds=%d led_gpio=%d speaker_gpio=%d tone_hz=%u", PROBE_ROUNDS,
             PROBE_LED_GPIO, PROBE_SPEAKER_GPIO, PROBE_TONE_HZ);
    ESP_ERROR_CHECK(gpio_reset_pin(PROBE_LED_GPIO));
    ESP_ERROR_CHECK(gpio_set_direction(PROBE_LED_GPIO, GPIO_MODE_OUTPUT));
    ESP_ERROR_CHECK(gpio_set_level(PROBE_LED_GPIO, 0));
    speaker_init();

    for (int round = 1; round <= PROBE_ROUNDS; round++) {
        ESP_LOGI(TAG, "PIN_PROBE round=%d elapsed_ms=%u", round, elapsed_ms());
        /* LED alone: level 1, then level 0 (polarity check by the observer) */
        ESP_ERROR_CHECK(gpio_set_level(PROBE_LED_GPIO, 1));
        log_step(PROBE_LED_GPIO, 1, "LED");
        vTaskDelay(pdMS_TO_TICKS(PROBE_LED_HOLD_MS));
        ESP_ERROR_CHECK(gpio_set_level(PROBE_LED_GPIO, 0));
        log_step(PROBE_LED_GPIO, 0, "LED");
        vTaskDelay(pdMS_TO_TICKS(PROBE_LED_HOLD_MS));
        /* speaker alone: three short tones */
        for (int b = 0; b < PROBE_BEEPS; b++) {
            speaker_set(1);
            log_step(PROBE_SPEAKER_GPIO, 1, "BUZZER");
            vTaskDelay(pdMS_TO_TICKS(PROBE_BEEP_ON_MS));
            speaker_set(0);
            log_step(PROBE_SPEAKER_GPIO, 0, "BUZZER");
            vTaskDelay(pdMS_TO_TICKS(PROBE_BEEP_OFF_MS));
        }
        vTaskDelay(pdMS_TO_TICKS(PROBE_ROUND_GAP_MS));
    }
    speaker_set(0);
    ESP_ERROR_CHECK(gpio_set_level(PROBE_LED_GPIO, 0));
    ESP_LOGI(TAG, "PIN_PROBE done elapsed_ms=%u", elapsed_ms());
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

#endif
