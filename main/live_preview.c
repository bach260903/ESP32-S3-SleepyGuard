#include "sdkconfig.h"

#if CONFIG_BRINGUP_LIVE_PREVIEW

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "esp_camera.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "soc/lcd_cam_struct.h"

#include "board_pins.h"
#include "bringup_config.h"

static const char *TAG = "preview";

#if CONFIG_BRINGUP_SPEAKER_VOICE_TEST
#include "hello_bach_pcm.h"
#endif

#if CONFIG_BRINGUP_SPEAKER_SERIES_TEST
static void speaker_series_test(void)
{
    const ledc_timer_config_t timer = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = LEDC_TIMER_8_BIT,
        .timer_num = LEDC_TIMER_1,
#if CONFIG_BRINGUP_SPEAKER_VOICE_TEST
        .freq_hz = 62500,
#else
        .freq_hz = 2000,
#endif
        .clk_cfg = LEDC_AUTO_CLK,
    };
    ESP_ERROR_CHECK(ledc_timer_config(&timer));
    const ledc_channel_config_t channel = {
        .gpio_num = GPIO_NUM_2,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = LEDC_CHANNEL_1,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = LEDC_TIMER_1,
        .duty = 0,
        .hpoint = 0,
    };
    ESP_ERROR_CHECK(ledc_channel_config(&channel));
#if CONFIG_BRINGUP_SPEAKER_VOICE_TEST
    vTaskDelay(pdMS_TO_TICKS(2000));
    ESP_LOGI(TAG, "VOICE_TEST gpio=2 sample_rate=8000 samples=%u phrase=Hello_my_name_is_Bach repeats=2", (unsigned)sizeof(hello_bach_pcm));
    for (unsigned repeat = 0; repeat < 2; ++repeat) {
        int64_t deadline = esp_timer_get_time();
        for (size_t i = 0; i < sizeof(hello_bach_pcm); ++i) {
            ESP_ERROR_CHECK(ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, hello_bach_pcm[i]));
            ESP_ERROR_CHECK(ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1));
            deadline += 125;
            while (esp_timer_get_time() < deadline) { }
            if ((i + 1) % 800 == 0) {
                vTaskDelay(1);
                deadline = esp_timer_get_time();
            }
        }
        ESP_ERROR_CHECK(ledc_stop(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, 0));
        vTaskDelay(pdMS_TO_TICKS(800));
    }
    ESP_LOGI(TAG, "VOICE_TEST finished gpio=2 level=0");
#else
    ESP_LOGI(TAG, "SPEAKER_TEST gpio=2 tone_hz=2000 beeps=3 on_ms=250 off_ms=750 series_resistor_required=200ohm");
    for (unsigned i = 0; i < 3; ++i) {
        ESP_ERROR_CHECK(ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, 128));
        ESP_ERROR_CHECK(ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1));
        vTaskDelay(pdMS_TO_TICKS(250));
        ESP_ERROR_CHECK(ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, 0));
        ESP_ERROR_CHECK(ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1));
        vTaskDelay(pdMS_TO_TICKS(750));
    }
    ESP_ERROR_CHECK(ledc_stop(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, 0));
    ESP_LOGI(TAG, "SPEAKER_TEST finished gpio=2 level=0");
#endif
}
#endif

#if CONFIG_BRINGUP_LED_WIRING_TEST
static void led_wiring_test(void *argument)
{
    (void)argument;
    for (;;) {
        gpio_set_level(GPIO_NUM_3, 1);
        vTaskDelay(pdMS_TO_TICKS(500));
        gpio_set_level(GPIO_NUM_3, 0);
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}
#endif

void live_preview_run(void)
{
#if CONFIG_BRINGUP_SPEAKER_SERIES_TEST
    speaker_series_test();
#endif
    const camera_config_t config = {
        .pin_pwdn = CAM_PIN_PWDN, .pin_reset = CAM_PIN_RESET,
        .pin_xclk = CAM_PIN_XCLK, .pin_sccb_sda = CAM_PIN_SDA,
        .pin_sccb_scl = CAM_PIN_SCL,
        .pin_d0 = CAM_PIN_D0, .pin_d1 = CAM_PIN_D1,
        .pin_d2 = CAM_PIN_D2, .pin_d3 = CAM_PIN_D3,
        .pin_d4 = CAM_PIN_D4, .pin_d5 = CAM_PIN_D5,
        .pin_d6 = CAM_PIN_D6, .pin_d7 = CAM_PIN_D7,
        .pin_vsync = CAM_PIN_VSYNC, .pin_href = CAM_PIN_HREF,
        .pin_pclk = CAM_PIN_PCLK,
        .xclk_freq_hz = BRINGUP_CAMERA_XCLK_HZ,
        .ledc_timer = LEDC_TIMER_0, .ledc_channel = LEDC_CHANNEL_0,
        .pixel_format = BRINGUP_CAMERA_PIXEL_FORMAT,
        .frame_size = BRINGUP_CAMERA_FRAME_SIZE,
        .fb_count = BRINGUP_CAMERA_FB_COUNT,
        .fb_location = CAMERA_FB_IN_PSRAM,
        .grab_mode = BRINGUP_CAMERA_GRAB_MODE,
        .jpeg_quality = BRINGUP_CAMERA_JPEG_QUALITY,
    };
    ESP_ERROR_CHECK(esp_camera_init(&config));
    sensor_t *sensor = esp_camera_sensor_get();
    if (sensor == NULL || sensor->id.PID != OV3660_PID ||
        LCD_CAM.cam_ctrl.cam_clk_sel != 3 ||
        LCD_CAM.cam_ctrl.cam_clkm_div_num != BRINGUP_CAMERA_XCLK_DIV) {
        ESP_LOGE(TAG, "Unexpected camera or XCLK divider");
        abort();
    }
    sensor->xclk_freq_hz = 160000000U / BRINGUP_CAMERA_XCLK_DIV;
    if (sensor->set_pll(sensor, 0, BRINGUP_CAMERA_PLL_MULTIPLIER,
                        1, 0, BRINGUP_CAMERA_PLL_PREDIV, 0, 1,
                        BRINGUP_CAMERA_PCLK_DIV) ||
        sensor->set_reg(sensor, 0x3814, 0xff, BRINGUP_CAMERA_SUBSAMPLE) ||
        sensor->set_reg(sensor, 0x3815, 0xff, BRINGUP_CAMERA_SUBSAMPLE) ||
        sensor->set_reg(sensor, 0x380c, 0xffff, BRINGUP_CAMERA_HTS) ||
        sensor->set_reg(sensor, 0x380e, 0xffff, BRINGUP_CAMERA_VTS)) {
        ESP_LOGE(TAG, "Sensor timing setup failed");
        abort();
    }
    usb_serial_jtag_vfs_set_tx_line_endings(ESP_LINE_ENDINGS_LF);
    ESP_LOGI(TAG, "READY RGB565 QVGA, full sensor window; USB JPEG preview");
#if CONFIG_BRINGUP_LED_WIRING_TEST
    const gpio_config_t led = {
        .pin_bit_mask = 1ULL << GPIO_NUM_3,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&led));
    gpio_set_level(GPIO_NUM_3, 0);
    ESP_LOGI(TAG, "LED_TEST gpio=3 period_ms=1000 duty=50%% buzzer_gpio2=untouched");
    xTaskCreate(led_wiring_test, "led_test", 2048, NULL, 3, NULL);
#endif
    const uint8_t marker[8] = {'C', 'A', 'M', 'J', 'P', 'G', '0', '1'};
    for (;;) {
        camera_fb_t *frame = esp_camera_fb_get();
        if (frame == NULL) {
            vTaskDelay(pdMS_TO_TICKS(20));
            continue;
        }
        uint8_t *jpeg = NULL;
        size_t length = 0;
        const bool ok = frame->width == BRINGUP_FRAME_WIDTH &&
                        frame->height == BRINGUP_FRAME_HEIGHT &&
                        frame->len == BRINGUP_FRAME_BYTES &&
                        frame2jpg(frame, 55, &jpeg, &length);
        esp_camera_fb_return(frame);
        if (ok && length > 4 && length < 100000 &&
            jpeg[0] == 0xff && jpeg[1] == 0xd8) {
            const uint32_t size = (uint32_t)length;
            const uint8_t header[4] = {
                (uint8_t)size, (uint8_t)(size >> 8),
                (uint8_t)(size >> 16), (uint8_t)(size >> 24),
            };
            fwrite(marker, 1, sizeof(marker), stdout);
            fwrite(header, 1, sizeof(header), stdout);
            fwrite(jpeg, 1, length, stdout);
            fflush(stdout);
        }
        free(jpeg);
        vTaskDelay(pdMS_TO_TICKS(1));
    }
}

#endif
