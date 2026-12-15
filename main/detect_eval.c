/* Feature 004 US3 (T010, T017): labelled bench run. The board first calibrates the eye threshold like
 * the normal firmware (D-019: 1 long beep = eyes open, 2 beeps = eyes closed, 3 beeps = done), then
 * plays its own cue schedule (1 beep = open the eyes, 2 beeps = close them, 3 beeps at the end) and logs
 * one EVAL_FRAME line of numbers per analysed frame with the current label (K during the calibration),
 * for tools/check_detect_log.py. The alert service does not run. No image data is kept or sent (D-009).
 * Enabled only by CONFIG_BRINGUP_DETECT_EVAL. */
#include "sdkconfig.h"

#if CONFIG_BRINGUP_DETECT_EVAL

#include <stdatomic.h>
#include <stdint.h>

#include "alert_logic.h"
#include "alert_output.h"
#include "bringup_camera.h"
#include "bringup_config.h"
#include "detect_service.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "eye_calib.h"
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

#if CONFIG_BRINGUP_DETECT_EVAL_POSTURE
/* posture run (head drop vs body movement, D-020 data): each step starts with 1 beep, the person follows
 * a numbered list. Labels: O open at the camera, C eyes closed sitting upright, H phone held at the chest,
 * L phone in the lap leaning over it, N simulated sleep (back against the seat, head drops, eyes closed),
 * F lean forward towards the camera with open eyes, R lean back with open eyes. About 83 s. */
static const cue_t CUES[] = {
    {'B', 3000, 0, "Hieu chinh xong, chuan bi buoc 1"},
    {'O', 6000, 1, "1 Nhin camera, mat mo"},
    {'C', 5000, 1, "2 Ngoi thang, nham mat"},
    {'O', 6000, 1, "3 Nhin camera, mat mo"},
    {'H', 8000, 1, "4 Cam dien thoai truoc nguc, nhin dien thoai"},
    {'O', 6000, 1, "5 Nhin camera, mat mo"},
    {'L', 8000, 1, "6 Dien thoai tren dui, cui nguoi xem"},
    {'O', 6000, 1, "7 Nhin camera, mat mo"},
    {'N', 6000, 1, "8 Gia ngu gat: lung tua ghe, dau guc xuong, nham mat"},
    {'O', 6000, 1, "9 Nhin camera, mat mo"},
    {'F', 6000, 1, "10 Chom nguoi toi gan camera, mat mo"},
    {'O', 6000, 1, "11 Nhin camera, mat mo"},
    {'R', 6000, 1, "12 Nga nguoi ra sau, mat mo, nhin camera"},
    {'O', 5000, 1, "13 Nhin camera, mat mo"},
};
#define EVAL_SETTLE_MS 1500U /* moving into a posture takes longer than opening or closing the eyes */
#else
/* after the calibration: 3 s pause, then 6 x (8 s open, 5 s closed), then 6 s open: about 87 s */
static const cue_t CUES[] = {
    {'B', 3000, 0, "Hieu chinh xong. Sap bat dau: 1 bip = MO mat, 2 bip = NHAM mat"},
    {'O', 8000, 1, "MO mat"}, {'C', 5000, 2, "NHAM mat"},
    {'O', 8000, 1, "MO mat"}, {'C', 5000, 2, "NHAM mat"},
    {'O', 8000, 1, "MO mat"}, {'C', 5000, 2, "NHAM mat"},
    {'O', 8000, 1, "MO mat"}, {'C', 5000, 2, "NHAM mat"},
    {'O', 8000, 1, "MO mat"}, {'C', 5000, 2, "NHAM mat"},
    {'O', 8000, 1, "MO mat"}, {'C', 5000, 2, "NHAM mat"},
    {'O', 6000, 1, "MO mat"},
};
#define EVAL_SETTLE_MS 1000U /* frames this soon after a cue are labelled B (reaction time) */
#endif

static atomic_char s_label = 'K'; /* K: calibration, not scored */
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

/* plays one D-019 calibration cue without blocking the frame loop */
static void cue_play_task(void *arg)
{
    const alert_cue_t cue = (alert_cue_t)(uintptr_t)arg;
    const uint64_t t0 = now_ms();
    bool on = false;
    uint32_t edge = 0;
    while (alert_cue_level(cue, now_ms() - t0, &on, &edge)) {
        alert_output_set(on, on);
        const TickType_t ticks = pdMS_TO_TICKS(edge ? edge : 1U);
        vTaskDelay(ticks ? ticks : 1);
    }
    alert_output_set(false, false);
    vTaskDelete(NULL);
}

static void play_cue(alert_cue_t cue)
{
    xTaskCreate(cue_play_task, "eval_cb", 2048, (void *)(uintptr_t)cue, 4, NULL);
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

static bool calib_step(eye_calib_t *calib, const bringup_frame_analysis_t *a, uint64_t at_ms)
{
    const eye_calib_event_t ev = eye_calib_frame(calib, a->eye_ok && !a->broken, a->p_closed, at_ms);
    switch (ev) {
    case CALIB_EV_CUE_OPEN: play_cue(ALERT_CUE_OPEN); break;
    case CALIB_EV_CUE_CLOSE: play_cue(ALERT_CUE_CLOSE); break;
    case CALIB_EV_CUE_DONE: play_cue(ALERT_CUE_DONE); break;
    case CALIB_EV_CUE_FAIL:
    case CALIB_EV_DEFAULT: play_cue(ALERT_CUE_FAIL); break;
    default: break;
    }
    if (ev == CALIB_EV_CUE_OPEN || ev == CALIB_EV_CUE_CLOSE) {
        ESP_LOGI(TAG, "CALIB_EVENT ev=%s attempt=%u at_ms=%llu", eye_calib_event_name(ev), (unsigned)calib->attempt + 1U,
                 (unsigned long long)at_ms);
    } else if (ev == CALIB_EV_CUE_FAIL) {
        ESP_LOGW(TAG, "CALIB_FAIL reason=%s med_open=%.3f med_closed=%.3f n_open=%u n_closed=%u attempt=%u at_ms=%llu",
                 calib->fail_reason, (double)calib->median_open, (double)calib->median_closed,
                 (unsigned)calib->n_open, (unsigned)calib->n_closed, (unsigned)calib->attempt,
                 (unsigned long long)at_ms);
    } else if (ev == CALIB_EV_CUE_DONE || ev == CALIB_EV_DEFAULT) {
        ESP_LOGI(TAG, "CALIB_DONE thr=%.3f med_open=%.3f med_closed=%.3f n_open=%u n_closed=%u attempts=%u default=%d at_ms=%llu",
                 (double)calib->threshold, (double)calib->median_open, (double)calib->median_closed,
                 (unsigned)calib->n_open, (unsigned)calib->n_closed, (unsigned)calib->attempt,
                 calib->used_default ? 1 : 0, (unsigned long long)at_ms);
    }
    return ev == CALIB_EV_MONITOR;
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
    eye_calib_t calib;
    eye_calib_init(&calib, detect_service_calib_config(), now_ms());
    bool calibrated = false;
    bringup_camera_set_analyzer(detect_service_analyze_frame);
    QueueHandle_t q = bringup_camera_start(1U, false);
    if (q == NULL) {
        ESP_LOGE(TAG, "EVAL_ABORT reason=camera_start");
        return;
    }
    while (!atomic_load(&s_done)) {
        bringup_camera_event_t ev;
        if (xQueueReceive(q, &ev, pdMS_TO_TICKS(500)) != pdTRUE) {
            continue;
        }
        if (ev.kind == BRINGUP_CAMERA_INIT_FAILED) {
            ESP_LOGE(TAG, "EVAL_ABORT reason=camera_init raw_error=%d", ev.raw_error);
            return;
        }
        if (ev.kind != BRINGUP_CAMERA_FRAME || !ev.analysis.analyzed) {
            continue;
        }
        const bringup_frame_analysis_t *a = &ev.analysis;
        if (!calibrated && calib_step(&calib, a, ev.at_ms)) {
            calibrated = true;
            ESP_LOGI(TAG, "CALIB_MONITOR thr=%.3f at_ms=%llu", (double)calib.threshold, (unsigned long long)ev.at_ms);
            xTaskCreate(cue_task, "eval_cue", 3072, NULL, 4, NULL);
        }
        char lab = atomic_load(&s_label);
        if (lab != 'K' && ev.at_ms < (uint64_t)atomic_load(&s_cue_ms) + EVAL_SETTLE_MS) {
            lab = 'B';
        }
        ESP_LOGI(TAG, "EVAL_FRAME t=%llu lab=%c face=%d eye_ok=%d p=%.3f pl=%.3f pr=%.3f broken=%d ms=%.1f d=%.1f "
                      "cx=%.1f cy=%.1f pit=%.3f mou=%.3f yaw=%.3f",
                 (unsigned long long)ev.at_ms, lab, a->face ? 1 : 0, a->eye_ok ? 1 : 0, (double)a->p_closed,
                 (double)a->p_left, (double)a->p_right, a->broken ? 1 : 0, (double)a->ms, (double)a->eye_dist_px,
                 (double)a->eye_cx, (double)a->eye_cy, (double)a->pitch, (double)a->mouth, (double)a->yaw);
    }
    ESP_LOGI(TAG, "EVAL_DONE");
    bringup_camera_request_stop();
}

#endif
