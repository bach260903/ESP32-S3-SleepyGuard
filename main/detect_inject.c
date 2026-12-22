/* Feature 008 bench (CONFIG_BRINGUP_DETECT_INJECT): analyses pictures that the PC sends over USB instead of the
 * camera, with the same face detectors, crops and models as the normal firmware. Lets the whole chain be measured
 * on public pictures with nobody in front of the camera (tools/make_inject_set.py, INJECT in
 * tools/serial_scenario.py). Pictures only come in; numbers go out. No camera, no alert service.
 *
 * One picture: "INJ1", id, flags, CRC-32 of the pixels (little-endian 32 bit each), then 320 x 240 RGB565
 * big-endian. flags: bits 0-7 = how many times the picture is analysed (1 = first full detection only, 3 = as
 * while tracking), bit 8 = forget the face track first. The PC waits for the INJ_RESULT line of a picture before
 * it sends the next one, so the receive buffer cannot overflow. */
#include "sdkconfig.h"

#if CONFIG_BRINGUP_DETECT_INJECT

#include <stdint.h>
#include <string.h>

#include "bringup_config.h"
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_rom_crc.h"
#include "esp_timer.h"
#include "face_eye.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define INJ_RX_BUFFER 12288U
#define INJ_PIXELS_TIMEOUT_MS 4000U

static const char *TAG = "inject";

static uint32_t now_ms32(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static bool read_all(uint8_t *dst, size_t n, uint32_t timeout_ms)
{
    const uint32_t t0 = now_ms32();
    for (size_t got = 0; got < n;) {
        const int r = usb_serial_jtag_read_bytes(dst + got, (uint32_t)(n - got), pdMS_TO_TICKS(50));
        if (r > 0) {
            got += (size_t)r;
        } else if (now_ms32() - t0 >= timeout_ms) {
            return false;
        }
    }
    return true;
}

/* waits for the next picture header, whatever came before it */
static void wait_magic(void)
{
    static const uint8_t MAGIC[4] = {'I', 'N', 'J', '1'};
    size_t k = 0;
    while (k < sizeof(MAGIC)) {
        uint8_t c;
        if (usb_serial_jtag_read_bytes(&c, 1, pdMS_TO_TICKS(100)) != 1) {
            continue;
        }
        k = c == MAGIC[k] ? k + 1U : (c == MAGIC[0] ? 1U : 0U);
    }
}

static void inject_task(void *arg)
{
    uint8_t *px = arg;
    ESP_LOGI(TAG, "EVAL_START inject=1 bytes=%u", (unsigned)BRINGUP_FRAME_BYTES);
    for (;;) {
        wait_magic();
        const uint32_t t0 = now_ms32();
        uint32_t head[3]; /* id, flags, crc */
        if (!read_all((uint8_t *)head, sizeof(head), 1000U) || !read_all(px, BRINGUP_FRAME_BYTES, INJ_PIXELS_TIMEOUT_MS)) {
            ESP_LOGW(TAG, "INJ_BAD reason=timeout");
            continue;
        }
        if (esp_rom_crc32_le(0, px, BRINGUP_FRAME_BYTES) != head[2]) {
            ESP_LOGW(TAG, "INJ_BAD reason=crc id=%u", (unsigned)head[0]);
            continue;
        }
        const uint32_t rx_ms = now_ms32() - t0;
        if (head[1] & 0x100U) {
            face_eye_reset();
        }
        unsigned n = head[1] & 0xffU;
        n = n == 0U ? 1U : (n > 10U ? 10U : n);
        face_eye_result_t r;
        for (unsigned i = 0; i < n; i++) {
            face_eye_analyze(px, BRINGUP_FRAME_WIDTH, BRINGUP_FRAME_HEIGHT, &r);
        }
        int kp[10] = {0};
        face_eye_last_keypoints(kp);
        ESP_LOGI(TAG, "INJ_RESULT id=%u face=%d mode=%u eye_ok=%d broken=%d p=%.3f pl=%.3f pr=%.3f d=%.1f py=%.3f "
                      "roll=%.1f ms=%.1f rx_ms=%u kp=%d,%d,%d,%d,%d,%d,%d,%d,%d,%d",
                 (unsigned)head[0], r.face ? 1 : 0, (unsigned)r.mode, r.eye_ok ? 1 : 0, r.broken ? 1 : 0,
                 (double)r.p_closed, (double)r.p_left, (double)r.p_right, (double)r.eye_dist_px, (double)r.p_yawn,
                 (double)r.roll_deg, (double)r.ms, (unsigned)rx_ms, kp[0], kp[1], kp[2], kp[3], kp[4], kp[5], kp[6],
                 kp[7], kp[8], kp[9]);
        vTaskDelay(1); /* let the idle task run (task watchdog) */
    }
}

void detect_inject_run(void)
{
    usb_serial_jtag_driver_config_t usj = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    usj.rx_buffer_size = INJ_RX_BUFFER;
    if (usb_serial_jtag_driver_install(&usj) != ESP_OK) {
        ESP_LOGE(TAG, "INJ_ABORT reason=usb_driver");
        return;
    }
    usb_serial_jtag_vfs_use_driver();
    face_eye_status_t st;
    const bool ok = face_eye_init(&st);
    ESP_LOGI(TAG, "DETECT_READY face_model=%s eye_model=%s selftest=%s worst_err=%.3f yawn_model=%s load_ms=%u",
             st.face_model_ok ? "ok" : "fail", st.eye_model_ok ? "ok" : "fail", st.selftest_ok ? "PASS" : "FAIL",
             (double)st.selftest_worst_err, st.yawn_model_ok ? "ok" : "off", st.load_ms);
    uint8_t *px = heap_caps_malloc(BRINGUP_FRAME_BYTES, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!ok || px == NULL) {
        ESP_LOGE(TAG, "INJ_ABORT reason=%s", px == NULL ? "memory" : "models");
        return;
    }
    /* same stack and priority as the camera worker, whose place this task takes */
    xTaskCreate(inject_task, "inject", BRINGUP_CAMERA_WORKER_STACK_BYTES, px, BRINGUP_CAMERA_WORKER_PRIORITY, NULL);
}

#endif
