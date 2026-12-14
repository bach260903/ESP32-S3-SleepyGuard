/* Feature 004 US3 (T010): labelled bench run. The board plays its own cue schedule on the speaker
 * (1 beep = open the eyes, 2 beeps = close them, 3 beeps = start/end) and logs one EVAL_FRAME line of
 * numbers per analysed frame with the current label, for tools/check_detect_log.py. The alert service
 * does not run. No image data is kept or sent (D-009). Enabled only by CONFIG_BRINGUP_DETECT_EVAL. */
#include "sdkconfig.h"

#if CONFIG_BRINGUP_DETECT_EVAL

#include <stdatomic.h>
#include <stdint.h>

#include "alert_output.h"
#include "bringup_camera.h"
#include "bringup_config.h"
#include "detect_service.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "face_eye.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static const char *TAG = "eval";

typedef struct {
    char label;       /* O open, C closed, B between (ignored) */
    uint32_t ms;      /* segment length */
    uint8_t beeps;
    const char *text; /* ASCII, also shown in the log */
} cue_t;

/* 8 s intro, then 6 x (8 s open, 5 s closed), then 6 s open: about 92 s */
static const cue_t CUES[] = {
    {'B', 8000, 3, "Ngoi truoc camera 40-60 cm, nhin thang camera. 1 bip = MO mat, 2 bip = NHAM mat"},
    {'O', 8000, 1, "MO mat"}, {'C', 5000, 2, "NHAM mat"},
    {'O', 8000, 1, "MO mat"}, {'C', 5000, 2, "NHAM mat"},
    {'O', 8000, 1, "MO mat"}, {'C', 5000, 2, "NHAM mat"},
    {'O', 8000, 1, "MO mat"}, {'C', 5000, 2, "NHAM mat"},
    {'O', 8000, 1, "MO mat"}, {'C', 5000, 2, "NHAM mat"},
    {'O', 8000, 1, "MO mat"}, {'C', 5000, 2, "NHAM mat"},
    {'O', 6000, 1, "MO mat"},
};
#define EVAL_SETTLE_MS 1000U /* frames this soon after a cue are labelled B (reaction time) */

static atomic_char s_label = 'B';
static atomic_uint s_cue_ms; /* ms since boot, 32 bits are enough for a bench run */
static atomic_bool s_done;

static uint64_t now_ms(void)
{
    return (uint64_t)(esp_timer_get_time() / 1000);
}

static void beeps(unsigned n)
{
    for (unsigned i = 0; i < n; i++) {
        alert_output_set(true, true);
        vTaskDelay(pdMS_TO_TICKS(150));
        alert_output_set(false, false);
        vTaskDelay(pdMS_TO_TICKS(200));
    }
}

static void cue_task(void *arg)
{
    (void)arg;
    for (size_t i = 0; i < sizeof(CUES) / sizeof(CUES[0]); i++) {
        const cue_t *c = &CUES[i];
        atomic_store(&s_cue_ms, (unsigned)now_ms());
        atomic_store(&s_label, c->label);
        ESP_LOGI(TAG, "EVAL_CUE label=%c t=%llu beeps=%u text=\"%s\"", c->label, (unsigned long long)now_ms(),
                 (unsigned)c->beeps, c->text);
        const uint64_t start = now_ms();
        beeps(c->beeps);
        const uint64_t spent = now_ms() - start;
        if (spent < c->ms) {
            vTaskDelay(pdMS_TO_TICKS(c->ms - spent));
        }
    }
    atomic_store(&s_label, 'B');
    beeps(3);
    atomic_store(&s_done, true);
    vTaskDelete(NULL);
}

void detect_eval_run(void)
{
    ESP_LOGI(TAG, "EVAL_START cues=%u settle_ms=%u", (unsigned)(sizeof(CUES) / sizeof(CUES[0])), EVAL_SETTLE_MS);
    if (alert_output_init() != ESP_OK) {
        ESP_LOGE(TAG, "EVAL_ABORT reason=speaker_init");
        return;
    }
    face_eye_status_t st;
    const bool ok = face_eye_init(&st);
    ESP_LOGI(TAG, "DETECT_READY face_model=%s eye_model=%s selftest=%s worst_err=%.3f load_ms=%u",
             st.face_model_ok ? "ok" : "fail", st.eye_model_ok ? "ok" : "fail", st.selftest_ok ? "PASS" : "FAIL",
             (double)st.selftest_worst_err, st.load_ms);
    if (!ok) {
        ESP_LOGE(TAG, "EVAL_ABORT reason=models");
        return;
    }
    bringup_camera_set_analyzer(detect_service_analyze_frame);
    QueueHandle_t q = bringup_camera_start(1U, false);
    if (q == NULL) {
        ESP_LOGE(TAG, "EVAL_ABORT reason=camera_start");
        return;
    }
    bool cues_started = false;
    while (!atomic_load(&s_done)) {
        bringup_camera_event_t ev;
        if (xQueueReceive(q, &ev, pdMS_TO_TICKS(500)) != pdTRUE) {
            continue;
        }
        if (ev.kind == BRINGUP_CAMERA_INIT_FAILED) {
            ESP_LOGE(TAG, "EVAL_ABORT reason=camera_init raw_error=%d", ev.raw_error);
            return;
        }
        if (ev.kind == BRINGUP_CAMERA_READY && !cues_started) {
            cues_started = true;
            xTaskCreate(cue_task, "eval_cue", 3072, NULL, 4, NULL);
            continue;
        }
        if (ev.kind != BRINGUP_CAMERA_FRAME || !ev.analysis.analyzed) {
            continue;
        }
        const bringup_frame_analysis_t *a = &ev.analysis;
        char lab = atomic_load(&s_label);
        if (ev.at_ms < (uint64_t)atomic_load(&s_cue_ms) + EVAL_SETTLE_MS) {
            lab = 'B';
        }
        ESP_LOGI(TAG, "EVAL_FRAME t=%llu lab=%c face=%d eye_ok=%d p=%.3f pl=%.3f pr=%.3f broken=%d ms=%.1f d=%.0f",
                 (unsigned long long)ev.at_ms, lab, a->face ? 1 : 0, a->eye_ok ? 1 : 0, (double)a->p_closed,
                 (double)a->p_left, (double)a->p_right, a->broken ? 1 : 0, (double)a->ms, (double)a->eye_dist_px);
    }
    ESP_LOGI(TAG, "EVAL_DONE");
    bringup_camera_request_stop();
}

#endif
