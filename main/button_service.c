/* Feature 007 (D-026): see button_service.h. */
#include "button_service.h"

#include <stdint.h>

#include "alert_service.h"
#include "board_pins.h"
#include "bringup_config.h"
#include "button_logic.h"
#include "driver/gpio.h"
#include "esp_err.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "trip_service.h"

static const char *TAG = "button";

static uint64_t now_ms(void)
{
    return (uint64_t)(esp_timer_get_time() / 1000);
}

static void button_task(void *arg)
{
    (void)arg;
    const button_config_t cfg = {BUTTON_DEBOUNCE_MS, BUTTON_HOLD_MS};
    button_t b;
    button_init(&b, &cfg, now_ms());
    const TickType_t poll = pdMS_TO_TICKS(BUTTON_POLL_MS) > 0 ? pdMS_TO_TICKS(BUTTON_POLL_MS) : 1;
    for (;;) {
        const uint64_t now = now_ms();
        const button_event_t ev = button_sample(&b, gpio_get_level(BOOT_BUTTON_GPIO) == BOOT_BUTTON_DOWN_LEVEL, now);
        if (ev != BUTTON_EV_NONE) {
            /* act first, log after: the console may be slow or not read at all */
            if (ev == BUTTON_EV_PRESS) {
                alert_service_post(ALERT_OBS_ACK, ALERT_SRC_BUTTON, NULL, NULL);
            } else {
                alert_service_request_calibration();
            }
            trip_service_event(TRIP_EV_BUTTON, ev == BUTTON_EV_PRESS ? 1U : 2U, 0U, 0U, 0U);
            ESP_LOGI(TAG, "BUTTON_EVENT ev=%s at_ms=%llu", button_event_name(ev), (unsigned long long)now);
        }
        vTaskDelay(poll);
    }
}

bool button_service_start(void)
{
    const button_config_t cfg = {BUTTON_DEBOUNCE_MS, BUTTON_HOLD_MS};
    const gpio_config_t io = {
        .pin_bit_mask = 1ULL << BOOT_BUTTON_GPIO,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    const esp_err_t err = button_config_valid(&cfg) ? gpio_config(&io) : ESP_ERR_INVALID_ARG;
    const bool ok = err == ESP_OK && xTaskCreate(button_task, "button", BUTTON_TASK_STACK_BYTES, NULL,
                                                 BUTTON_TASK_PRIORITY, NULL) == pdPASS;
    ESP_LOGI(TAG, "BUTTON_READY gpio=%d hold_ms=%u result=%s", BOOT_BUTTON_GPIO, (unsigned)BUTTON_HOLD_MS,
             ok ? "ok" : (err == ESP_OK ? "no_task" : esp_err_to_name(err)));
    return ok;
}
