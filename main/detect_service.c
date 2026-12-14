/* Feature 004 detect service. See detect_service.h. Numbers only: no image data leaves the worker. */
#include "detect_service.h"

#include <stddef.h>

#include "alert_service.h"
#include "bringup_config.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "eye_decision.h"
#include "face_eye.h"

static const char *TAG = "detect";

static bool s_detect_ok;
static const char *s_init_cause = "not_started";
static eye_decision_t s_decision;
static unsigned s_worker_seen; /* camera worker task only */

/* report window (supervisor task only) */
static struct {
    uint64_t start_ms;
    unsigned frames, analyzed, face, eye_ok, broken;
    float ms_sum, ms_max;
} s_win;

static const eye_decision_config_t EYE_CFG = {
    EYE_CLOSED_THRESHOLD, EYE_HYSTERESIS, EYE_FACE_LOST_MS, EYE_BROKEN_RUN_FAULT, EYE_BROKEN_CLEAR_MS,
};

/* camera worker context: runs before esp_camera_fb_return */
void detect_service_analyze_frame(const uint8_t *rgb565, unsigned width, unsigned height, unsigned worker_index,
                          bringup_frame_analysis_t *out)
{
    if (worker_index != s_worker_seen) {
        face_eye_reset(); /* new camera worker: no stale track, no stale previous frame */
        s_worker_seen = worker_index;
    }
    face_eye_result_t r;
    face_eye_analyze(rgb565, width, height, &r);
    out->broken = r.broken;
    out->face = r.face;
    out->eye_ok = r.eye_ok;
    out->mode = r.mode;
    out->p_closed = r.p_closed;
    out->p_left = r.p_left;
    out->p_right = r.p_right;
    out->eye_dist_px = r.eye_dist_px;
    out->ms = r.ms;
}

static void post_detector_fault(void)
{
    alert_service_post(ALERT_OBS_CAMERA_FAULT, ALERT_SRC_CAMERA, "DETECTOR_INIT", s_init_cause);
}

bool detect_service_start(void)
{
    face_eye_status_t st;
    s_detect_ok = face_eye_init(&st);
    s_init_cause = !st.face_model_ok ? "face_model" : (!st.eye_model_ok ? "eye_model" : (!st.selftest_ok ? "eye_selftest" : "ok"));
    ESP_LOGI(TAG, "DETECT_READY face_model=%s eye_model=%s selftest=%s worst_err=%.3f load_ms=%u internal_free=%u psram_free=%u",
             st.face_model_ok ? "ok" : "fail", st.eye_model_ok ? "ok" : "fail", st.selftest_ok ? "PASS" : "FAIL",
             (double)st.selftest_worst_err, st.load_ms,
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
    if (!eye_decision_config_valid(&EYE_CFG)) {
        ESP_LOGE(TAG, "DETECT_CONFIG invalid eye decision config");
        s_detect_ok = false;
        s_init_cause = "eye_config";
    }
    eye_decision_init(&s_decision, &EYE_CFG, 0);
    bringup_camera_set_analyzer(detect_service_analyze_frame);
    if (!s_detect_ok) {
        post_detector_fault(); /* fault pattern at once; the camera keeps running for diagnostics */
    }
    return s_detect_ok;
}

static void post_obs(eye_out_t out)
{
    switch (out) {
    case EYE_OUT_OPEN: alert_service_post(ALERT_OBS_OPEN, ALERT_SRC_CAMERA, NULL, NULL); break;
    case EYE_OUT_CLOSED: alert_service_post(ALERT_OBS_CLOSED, ALERT_SRC_CAMERA, NULL, NULL); break;
    case EYE_OUT_NO_FACE: alert_service_post(ALERT_OBS_NO_FACE, ALERT_SRC_CAMERA, NULL, NULL); break;
    case EYE_OUT_FAULT_GARBLED:
        alert_service_post(ALERT_OBS_CAMERA_FAULT, ALERT_SRC_CAMERA, "FRAME_GARBLED", "garbled_frames");
        break;
    case EYE_OUT_RECOVERED: alert_service_post(ALERT_OBS_CAMERA_RECOVERED, ALERT_SRC_CAMERA, NULL, NULL); break;
    default: break;
    }
}

void detect_service_on_frame(const bringup_camera_event_t *event)
{
    const bringup_frame_analysis_t *a = &event->analysis;
    if (s_win.frames == 0U) {
        s_win.start_ms = event->at_ms;
    }
    s_win.frames++;
    if (!a->analyzed) {
        return;
    }
    s_win.analyzed++;
    s_win.broken += a->broken;
    s_win.face += a->face;
    s_win.eye_ok += a->eye_ok;
    s_win.ms_sum += a->ms;
    if (a->ms > s_win.ms_max) {
        s_win.ms_max = a->ms;
    }
    if (!s_detect_ok) {
        return; /* DETECTOR_INIT stays active: no eye decisions from an unusable model */
    }
    const eye_frame_t f = {a->broken, a->face, a->eye_ok, a->p_closed};
    const eye_out_t out = eye_decision_frame(&s_decision, &f, event->at_ms);
    if (out != EYE_OUT_NONE) {
        post_obs(out);
        ESP_LOGI(TAG, "EYE_DECISION obs=%s p=%.2f pl=%.2f pr=%.2f face=%d d=%.0f at_ms=%llu", eye_out_name(out),
                 (double)a->p_closed, (double)a->p_left, (double)a->p_right, a->face ? 1 : 0, (double)a->eye_dist_px,
                 (unsigned long long)event->at_ms);
    }
}

void detect_service_camera_recovered(uint64_t at_ms)
{
    /* the camera was restarted: forget the old eye state and any garbled-frame run */
    eye_decision_init(&s_decision, &EYE_CFG, at_ms);
    if (!s_detect_ok) {
        post_detector_fault(); /* a camera recovery does not repair the models */
    }
}

void detect_service_report(uint64_t at_ms)
{
    const uint64_t elapsed = at_ms > s_win.start_ms ? at_ms - s_win.start_ms : 0U;
    const unsigned good = s_win.analyzed - s_win.broken;
    ESP_LOGI(TAG, "DETECT_REPORT frames=%u analyzed=%u face_pct=%.1f eye_ok_pct=%.1f broken=%u fps=%.2f ms_mean=%.1f ms_max=%.1f detect_ok=%d at_ms=%llu",
             s_win.frames, s_win.analyzed, good ? 100.0 * s_win.face / good : 0.0,
             good ? 100.0 * s_win.eye_ok / good : 0.0, s_win.broken,
             elapsed ? 1000.0 * s_win.analyzed / (double)elapsed : 0.0,
             s_win.analyzed ? (double)(s_win.ms_sum / (float)s_win.analyzed) : 0.0, (double)s_win.ms_max,
             s_detect_ok ? 1 : 0, (unsigned long long)at_ms);
    s_win.frames = 0U;
    s_win.analyzed = 0U;
    s_win.face = 0U;
    s_win.eye_ok = 0U;
    s_win.broken = 0U;
    s_win.ms_sum = 0.0f;
    s_win.ms_max = 0.0f;
    s_win.start_ms = at_ms;
}
