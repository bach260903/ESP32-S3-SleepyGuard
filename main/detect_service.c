/* Feature 004 detect service. See detect_service.h. Numbers only: no image data leaves the worker. */
#include "detect_service.h"

#include <stddef.h>

#include "alert_service.h"
#include "bringup_config.h"
#include "drowsy_monitor.h"
#include "trip_service.h"
#include "yawn_detect.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "eye_auto.h"
#include "eye_calib.h"
#include "eye_decision.h"
#include "face_eye.h"
#include "posture_gate.h"

static const char *TAG = "detect";

static bool s_detect_ok;
static const char *s_init_cause = "not_started";
static eye_decision_t s_decision;
static eye_auto_t s_auto;         /* D-034: the start of the watch and the running threshold */
static bool s_auto_ok;
static float s_thr_told;          /* the threshold as last logged and recorded */
static eye_calib_t s_calib;       /* D-019, only when asked for */
static bool s_calibrating;        /* a calibration is running or waiting for steady eyes */
static bool s_monitoring;         /* OPEN/CLOSED go to the alert service: off until the watch starts, and
                                   * while a calibration attempt is measuring (D-028) */
static posture_model_t s_posture; /* D-028: the driving postures of this trip */
static bool s_posture_ok;
static drowsy_monitor_t s_drowsy; /* D-021, supervisor task only */
static bool s_drowsy_on;
static bool s_trip; /* D-026: a trip has started: a later calibration keeps its history */
static drowsy_advice_t s_drowsy_last;
static yawn_detect_t s_yawn; /* feature 006, supervisor task only */
static const yawn_config_t YAWN_CFG = {YAWN_ON_THR, YAWN_OFF_THR, YAWN_MIN_MS, YAWN_MAX_MS, YAWN_GAP_MS,
                                       YAWN_MEAN_THR, YAWN_BUSY_MAX, YAWN_BUSY_MS};
static unsigned s_worker_seen; /* camera worker task only */

/* report window (supervisor task only) */
static struct {
    uint64_t start_ms;
    unsigned frames, analyzed, face, eye_ok, broken, away, nod, other;
    float ms_sum, ms_max;
} s_win;

static const eye_decision_config_t EYE_CFG = {
    EYE_CLOSED_THRESHOLD, EYE_HYSTERESIS, EYE_FACE_LOST_MS, EYE_BROKEN_RUN_FAULT, EYE_BROKEN_CLEAR_MS,
    EYE_AWAY_CANCEL_MS, EYE_AWAY_HOLD_MS, EYE_CLOSED_THRESHOLD, SURE_MEAN_MS, DOUBT_HOLD_MS, ALERT_ALARM_MS,
};
_Static_assert(EYE_AWAY_CANCEL_MS < ALERT_SUSPECT_MS, "D-020: a cancelled closure must never reach SUSPECT");

static const posture_gate_config_t POSTURE_CFG = {
    POSTURE_MAX_DY, POSTURE_MAX_DX, POSTURE_MIN_SCALE, POSTURE_MAX_SCALE, POSTURE_TIP_PITCH, POSTURE_TILT_ROLL_DEG,
    POSTURE_MAX_YAW,
};

static const posture_learn_config_t LEARN_CFG = {
    POSTURE_KEEP_MS, POSTURE_GAP_MS, POSTURE_SAME, POSTURE_MIN_OPEN, POSTURE_FAR_DIST, POSTURE_FAR_MS, ALERT_SUSPECT_MS,
};

static const drowsy_config_t DROWSY_CFG = {
    DROWSY_PERCLOS_WINDOW_S, DROWSY_MIN_COVERAGE, DROWSY_PERCLOS_L1, DROWSY_PERCLOS_L1_DELTA, DROWSY_PERCLOS_L2,
    DROWSY_PERCLOS_L2_DELTA, DROWSY_PERCLOS_MAX_BASE, DROWSY_LONG_CLOSURE_MS, DROWSY_LONG_WINDOW_MS,
    DROWSY_LONG_L1_COUNT, ALERT_ALARM_MS, DROWSY_MICRO_WINDOW_MS, DROWSY_MICRO_L2_COUNT, DROWSY_DRIVE_BREAK_MS,
    DROWSY_REST_MS, DROWSY_L1_REPEAT_MS, DROWSY_L2_REPEAT_MS, DROWSY_YAWN_WINDOW_MS, DROWSY_YAWN_L1_COUNT,
};

const drowsy_config_t *detect_service_drowsy_config(void)
{
    return &DROWSY_CFG;
}

static const eye_calib_config_t CALIB_CFG = {
    CALIB_FACE_STEADY_MS, CALIB_OPEN_MS, CALIB_OPEN_SETTLE_MS, CALIB_CLOSED_MS, CALIB_CLOSED_SETTLE_MS,
    CALIB_MIN_OPEN_FRAMES, CALIB_MIN_CLOSED_FRAMES, CALIB_MIN_SEPARATION, CALIB_THR_MIN, CALIB_THR_MAX,
    EYE_CLOSED_THRESHOLD, CALIB_MAX_ATTEMPTS, CALIB_RETRY_PAUSE_MS, CALIB_GRACE_MS,
    CALIB_MAX_OPEN, CALIB_FALLBACK_MARGIN, CALIB_FALLBACK_MIN, CALIB_STEADY_GAP_MS, CALIB_WAIT_MS, EYE_HYSTERESIS,
    CALIB_AT,
};

static const eye_auto_config_t AUTO_CFG = {
    START_STEADY_MS, START_GAP_MS, START_WAIT_MS, START_SAME, START_MAX_P, LEVEL_TAU_MS, LEVEL_QUANTILE,
    LEVEL_CLOSED_WEIGHT, LEVEL_CLOSED, LEVEL_AT, SURE_AT, CALIB_THR_MIN, CALIB_THR_MAX, EYE_HYSTERESIS,
};

/* camera worker context: runs before esp_camera_fb_return */
void detect_service_analyze_frame(const uint8_t *rgb565, unsigned width, unsigned height, unsigned worker_index,
                          bringup_frame_analysis_t *out)
{
    if (worker_index != s_worker_seen) {
        face_eye_reset(); /* new camera worker or zoom window: no stale track, no stale previous frame */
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
    out->eye_cx = r.eye_cx;
    out->eye_cy = r.eye_cy;
    out->pitch = r.pitch;
    out->mouth = r.mouth;
    out->yaw = r.yaw;
    out->roll_deg = r.roll_deg;
    out->p_yawn = r.p_yawn;
    out->p_v2 = r.p_v2;
    out->p_v4 = r.p_v4;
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
    ESP_LOGI(TAG, "YAWN_READY model=%s selftest_err=%.3f config=%s", st.yawn_model_ok ? "ok" : "off",
             (double)st.yawn_selftest_err, yawn_config_valid(&YAWN_CFG) ? "ok" : "invalid");
    yawn_init(&s_yawn, &YAWN_CFG);
    if (!eye_decision_config_valid(&EYE_CFG)) {
        ESP_LOGE(TAG, "DETECT_CONFIG invalid eye decision config");
        s_detect_ok = false;
        s_init_cause = "eye_config";
    }
    eye_decision_init(&s_decision, &EYE_CFG, 0);
    eye_calib_init(&s_calib, &CALIB_CFG, 0);
    s_calibrating = false;
    s_monitoring = false;
    s_trip = false;
    s_drowsy_on = false;
    s_drowsy_last = (drowsy_advice_t){0};
    s_posture_ok = posture_gate_config_valid(&POSTURE_CFG) && posture_learn_config_valid(&LEARN_CFG);
    if (!s_posture_ok) {
        ESP_LOGE(TAG, "POSTURE_CONFIG invalid: posture gate off");
    }
    posture_model_init(&s_posture, &(posture_baseline_t){0}); /* no posture yet: the gate stays open */
    s_auto_ok = eye_auto_config_valid(&AUTO_CFG);
    eye_auto_init(&s_auto, &AUTO_CFG, 0);
    if (!s_auto_ok) {
        ESP_LOGE(TAG, "START_CONFIG invalid: watching with the default threshold %.2f", (double)EYE_CLOSED_THRESHOLD);
        s_monitoring = true;
        drowsy_init(&s_drowsy, &DROWSY_CFG, 0); /* D-021 runs from the start (no personal PERCLOS baseline later) */
        s_trip = true;
        s_drowsy_on = drowsy_config_valid(&DROWSY_CFG);
    }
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

const eye_calib_config_t *detect_service_calib_config(void)
{
    return &CALIB_CFG;
}

const eye_auto_config_t *detect_service_auto_config(void)
{
    return &AUTO_CFG;
}

const eye_decision_config_t *detect_service_eye_config(void)
{
    return &EYE_CFG;
}

const posture_gate_config_t *detect_service_posture_config(void)
{
    return &POSTURE_CFG;
}

const posture_learn_config_t *detect_service_posture_learn_config(void)
{
    return &LEARN_CFG;
}

posture_t detect_service_posture_of(const bringup_frame_analysis_t *a)
{
    const posture_t p = {a->eye_dist_px, a->eye_cx, a->eye_cy, a->pitch, a->roll_deg, a->yaw};
    return p;
}

/* D-028: the eye alarm rests only while a calibration attempt is measuring, from its first beep on. A running
 * SUSPECT or ALARM is ended there, else it would sound on and the cues would be skipped. */
static void suspend_monitoring(uint64_t at_ms)
{
    if (!s_monitoring) {
        return;
    }
    alert_service_post(ALERT_OBS_OPEN, ALERT_SRC_CAMERA, NULL, NULL);
    if (s_drowsy_on) {
        drowsy_eye_opened(&s_drowsy, at_ms, true); /* a closure cut here is not a measurement */
    }
    s_monitoring = false;
}

/* after a failed attempt, or a new calibration asked for in the middle of one: on with the threshold in use */
static void resume_monitoring(void)
{
    if (s_monitoring || !s_trip) {
        return; /* running, or the watch has not started yet */
    }
    /* the next readable frame reports the eyes afresh */
    (void)eye_decision_set_levels(&s_decision, s_decision.config.closed_thr, s_decision.config.hyst, s_decision.config.sure_thr);
    s_monitoring = true;
}

/* logs and records the threshold in use. how: 0 measured, 3 started by itself, 4 follows the driver (trip_log.h) */
static void tell_threshold(uint32_t how, uint64_t at_ms)
{
    s_thr_told = s_auto.thr;
    ESP_LOGI(TAG, "EYE_LEVEL how=%s thr=%.3f hyst=%.3f open=%.3f closed=%.3f at_ms=%llu",
             how == 0U ? "measured" : (how == 3U ? "start" : "follows"), (double)s_auto.thr, (double)s_auto.hyst,
             (double)s_auto.level, (double)s_auto.config.closed_level, (unsigned long long)at_ms);
    trip_service_event(TRIP_EV_CALIB, (uint32_t)(1000.0f * s_auto.thr), (uint32_t)(1000.0f * s_auto.level),
                       (uint32_t)(1000.0f * s_auto.config.closed_level), how);
}

static void use_posture(const posture_baseline_t *b, uint64_t at_ms)
{
    posture_model_init(&s_posture, b);
    ESP_LOGI(TAG, "CALIB_POSTURE valid=%d d=%.1f cx=%.1f cy=%.1f pit=%.3f roll=%.1f yaw=%.2f gate=%s at_ms=%llu",
             b->valid ? 1 : 0, (double)b->base.d, (double)b->base.cx, (double)b->base.cy, (double)b->base.pitch,
             (double)b->base.roll_deg, (double)b->base.yaw, b->valid && s_posture_ok ? "on" : "off",
             (unsigned long long)at_ms);
}

/* the watch begins, or goes on with measured levels */
static void begin_watch(const posture_baseline_t *posture, uint64_t at_ms)
{
    if (!eye_decision_set_levels(&s_decision, s_auto.thr, s_auto.hyst, s_auto.sure)) {
        ESP_LOGE(TAG, "EYE_LEVEL refused thr=%.3f, keeping %.3f", (double)s_auto.thr, (double)s_decision.config.closed_thr);
    }
    s_monitoring = true;
    if (s_trip) {
        drowsy_recalibrated(&s_drowsy, at_ms); /* D-026: same trip, new threshold: only PERCLOS starts again */
    } else {
        drowsy_init(&s_drowsy, &DROWSY_CFG, at_ms); /* D-021: the trip starts now */
        s_trip = true;
    }
    s_drowsy_on = drowsy_config_valid(&DROWSY_CFG);
    ESP_LOGI(TAG, "CALIB_MONITOR thr=%.3f drowsy=%s at_ms=%llu", (double)s_decision.config.closed_thr,
             s_drowsy_on ? "on" : "off", (unsigned long long)at_ms);
    use_posture(posture, at_ms);
}

/* D-034: a readable frame of the driver outside a calibration attempt. Starts the watch by itself; from then on the
 * threshold follows the way the open eyes read */
static void auto_step(const posture_t *pose, float p, uint64_t at_ms)
{
    const eye_auto_event_t ev = eye_auto_frame(&s_auto, pose, p, s_decision.eye == EYE_STATE_CLOSED, at_ms);
    if (ev == EYE_AUTO_START) {
        begin_watch(&s_auto.posture, at_ms);
        tell_threshold(3U, at_ms);
        alert_service_cue(ALERT_CUE_DONE); /* 3 beeps: watching */
    } else if (ev == EYE_AUTO_POSTURE) {
        use_posture(&s_auto.posture, at_ms);
    } else if (s_monitoring) {
        (void)eye_decision_adjust(&s_decision, s_auto.thr, s_auto.hyst, s_auto.sure);
        if (s_auto.thr - s_thr_told >= LEVEL_REPORT || s_thr_told - s_auto.thr >= LEVEL_REPORT) {
            tell_threshold(4U, at_ms);
        }
    }
}

static void calib_event(eye_calib_event_t ev, uint64_t at_ms)
{
    const eye_calib_t *c = &s_calib;
    switch (ev) {
    case CALIB_EV_CUE_OPEN:
        suspend_monitoring(at_ms);
        alert_service_cue(ALERT_CUE_OPEN);
        ESP_LOGI(TAG, "CALIB_EVENT ev=%s attempt=%u at_ms=%llu", eye_calib_event_name(ev), (unsigned)c->attempt + 1U,
                 (unsigned long long)at_ms);
        break;
    case CALIB_EV_CUE_CLOSE:
        alert_service_cue(ALERT_CUE_CLOSE);
        ESP_LOGI(TAG, "CALIB_EVENT ev=%s attempt=%u at_ms=%llu", eye_calib_event_name(ev), (unsigned)c->attempt + 1U,
                 (unsigned long long)at_ms);
        break;
    case CALIB_EV_CUE_FAIL:
    case CALIB_EV_KEEP:
        alert_service_cue(ALERT_CUE_FAIL);
        ESP_LOGW(TAG, "%s reason=%s med_open=%.3f med_closed=%.3f n_open=%u n_closed=%u attempt=%u thr=%.3f at_ms=%llu",
                 ev == CALIB_EV_KEEP ? "CALIB_KEEP" : "CALIB_FAIL", c->fail_reason, (double)c->median_open,
                 (double)c->median_closed, (unsigned)c->n_open, (unsigned)c->n_closed, (unsigned)c->attempt,
                 (double)s_decision.config.closed_thr, (unsigned long long)at_ms);
        trip_service_event(TRIP_EV_CALIB_FAIL, c->attempt, (uint32_t)(1000.0f * c->median_open),
                           (uint32_t)(1000.0f * c->median_closed), 0U);
        s_calibrating = ev != CALIB_EV_KEEP;
        resume_monitoring(); /* until the next attempt begins, or for good */
        break;
    case CALIB_EV_CUE_DONE:
        alert_service_cue(ALERT_CUE_DONE);
        ESP_LOGI(TAG, "CALIB_DONE thr=%.3f hyst=%.3f med_open=%.3f med_closed=%.3f n_open=%u n_closed=%u attempts=%u default=0 at_ms=%llu",
                 (double)c->threshold, (double)c->hyst, (double)c->median_open, (double)c->median_closed,
                 (unsigned)c->n_open, (unsigned)c->n_closed, (unsigned)c->attempt, (unsigned long long)at_ms);
        break;
    case CALIB_EV_MONITOR:
        s_calibrating = false;
        eye_auto_measured(&s_auto, c->median_open, c->median_closed, c->posture.valid, at_ms);
        begin_watch(&c->posture, at_ms);
        tell_threshold(0U, at_ms);
        break;
    default: break;
    }
}

/* D-021: feed the drowsiness monitor and play its break advice (supervisor task) */
static void drowsy_step(const bringup_frame_analysis_t *a, const posture_frame_t *pf, eye_out_t out, bool cancelled,
                        bool from_hold, uint64_t at_ms)
{
    if (out == EYE_OUT_CLOSED) {
        drowsy_eye_closed(&s_drowsy, at_ms, !from_hold);
    } else if (out == EYE_OUT_OPEN || out == EYE_OUT_NO_FACE || out == EYE_OUT_FAULT_GARBLED) {
        drowsy_eye_opened(&s_drowsy, at_ms, cancelled);
    } else if (from_hold) {
        drowsy_eye_uncount(&s_drowsy); /* a running closure was kept only because the look down lasted the hold */
    }
    /* feature 006: yawns. Every frame counts: without a reading (no face, no yawn model: p_yawn < 0) a mouth
     * that was open has to be seen open again within the gap time */
    uint32_t yawn_ms = 0;
    if (yawn_frame(&s_yawn, a->broken || !pf->use_eyes ? -1.0f : a->p_yawn, at_ms, &yawn_ms)) {
        drowsy_yawn(&s_drowsy, at_ms);
        ESP_LOGI(TAG, "YAWN_EVENT ms=%u count=%u at_ms=%llu", (unsigned)yawn_ms, (unsigned)s_yawn.yawns,
                 (unsigned long long)at_ms);
        trip_service_event(TRIP_EV_YAWN, yawn_ms, 0U, 0U, 0U);
    }
    const bool usable = a->face && a->eye_ok && !a->broken && pf->cls != POSTURE_AWAY;
    const bool closed = s_decision.eye == EYE_STATE_CLOSED;
    drowsy_frame(&s_drowsy, at_ms, a->face && pf->face, usable, closed);
    /* advice waits while a closure (and so maybe SUSPECT or ALARM) runs: the alert would skip it */
    const drowsy_advice_t adv = drowsy_update(&s_drowsy, at_ms, !closed);
    if (adv.cue != DROWSY_CUE_NONE || adv.level != s_drowsy_last.level) {
        ESP_LOGI(TAG, "DROWSY_ADVICE level=%d reasons=0x%02x cue=%s perclos=%.3f base=%.3f coverage=%.2f long=%u micro=%u drive_s=%llu at_ms=%llu",
                 adv.level, (unsigned)adv.reasons, drowsy_cue_name(adv.cue), (double)adv.perclos,
                 (double)s_drowsy.base_perclos, (double)adv.coverage, (unsigned)adv.long_count,
                 (unsigned)adv.micro_count, (unsigned long long)(adv.drive_ms / 1000U), (unsigned long long)at_ms);
        if (adv.cue != DROWSY_CUE_NONE) {
            trip_service_event(TRIP_EV_ADVICE, (uint32_t)adv.level, adv.reasons,
                               adv.perclos > 0.0f ? (uint32_t)(1000.0f * adv.perclos) : 0U, 0U);
        }
    }
    /* D-023: one sound per level, whatever the reason (the log names the reason) */
    if (adv.cue == DROWSY_CUE_L2) {
        alert_service_cue(ALERT_CUE_REST2);
    } else if (adv.cue != DROWSY_CUE_NONE) {
        alert_service_cue(ALERT_CUE_REST1);
    }
    s_drowsy_last = adv;
}

/* Feature 009: the numbers behind the decisions, about ten times a second, only while tools/xem_truc_tiep.html asks
 * for them (alert_service_live). Numbers only, over the USB console, which never holds this task up for long. */
static void live_line(const bringup_frame_analysis_t *a, const posture_frame_t *pf, uint64_t at_ms)
{
    static uint64_t last_ms;
    if (at_ms - last_ms < LIVE_EVERY_MS || !alert_service_live()) {
        return;
    }
    last_ms = at_ms;
    const drowsy_advice_t *d = &s_drowsy_last;
    ESP_LOGI(TAG, "LIVE t=%llu st=%s mon=%d cal=%s f=%d e=%d p=%.2f l=%.2f r=%.2f th=%.2f op=%.2f y=%.2f yb=%.2f ps=%s d=%.0f x=%.0f yy=%.0f z=%.1f "
                  "lv=%d pc=%.3f pb=%.3f lo=%u mi=%u yw=%u dr=%llu su=%.2f lk=%u pi=%.2f ro=%.0f ya=%.2f",
             (unsigned long long)at_ms, alert_phase_name(alert_service_phase()), s_monitoring ? 1 : 0,
             s_calibrating ? eye_calib_phase_name(s_calib.phase) : (s_trip ? "DONE" : "START"), a->face ? 1 : 0, a->eye_ok ? 1 : 0,
             (double)a->p_closed, (double)a->p_left, (double)a->p_right, (double)s_decision.config.closed_thr,
             (double)eye_decision_open_below(&s_decision), (double)a->p_yawn, (double)s_yawn.busy,
             pf->use_eyes ? posture_class_name(pf->cls) : "OTHER", (double)a->eye_dist_px, (double)a->eye_cx,
             (double)a->eye_cy, (double)a->zoom, d->level, (double)d->perclos, (double)s_drowsy.base_perclos,
             (unsigned)d->long_count, (unsigned)d->micro_count, (unsigned)d->yawn_count,
             (unsigned long long)(d->drive_ms / 1000U), (double)s_decision.config.sure_thr,
             (unsigned)eye_decision_looks_closed_ms(&s_decision, at_ms), (double)a->pitch, (double)a->roll_deg, (double)a->yaw);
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
    if (alert_service_take_calibrate_request() && eye_calib_config_valid(&CALIB_CFG)) {
        /* D-019 / D-026: calibrate (parked). The threshold in use goes on until the first beep, and stays
         * if the eyes cannot be measured (D-028, D-034) */
        eye_calib_restart(&s_calib, true, event->at_ms);
        s_calibrating = true;
        resume_monitoring();
        ESP_LOGI(TAG, "CALIB_START reason=request trip=%d at_ms=%llu", s_trip ? 1 : 0, (unsigned long long)event->at_ms);
    }
    const posture_t pose = detect_service_posture_of(a);
    if (s_calibrating) {
        if (a->face && !a->broken) {
            eye_calib_posture(&s_calib, &pose, event->at_ms);
        }
        calib_event(eye_calib_frame(&s_calib, a->eye_ok && !a->broken, a->p_closed, event->at_ms), event->at_ms);
    }
    /* D-020 / D-028: posture against the driving postures of this trip (NORMAL without one) */
    posture_frame_t pf = {POSTURE_NORMAL, true, true, false};
    if (s_monitoring && a->face && !a->broken && s_posture_ok) {
        pf = posture_model_frame(&s_posture, &POSTURE_CFG, &LEARN_CFG, &pose, a->eye_ok,
                                 a->p_closed < eye_decision_open_below(&s_decision),
                                 eye_decision_closed_ms(&s_decision, event->at_ms), event->at_ms);
        if (pf.learned) {
            ESP_LOGI(TAG, "POSTURE_LEARNED n=%u d=%.1f cx=%.1f cy=%.1f pit=%.3f roll=%.1f yaw=%.2f at_ms=%llu",
                     (unsigned)s_posture.learned, (double)s_posture.mean.d, (double)s_posture.mean.cx,
                     (double)s_posture.mean.cy, (double)s_posture.mean.pitch, (double)s_posture.mean.roll_deg,
                     (double)s_posture.mean.yaw, (unsigned long long)event->at_ms);
            trip_service_event(TRIP_EV_POSTURE, s_posture.learned, 0U, 0U, 0U);
        }
    }
    /* not while an attempt measures: then the eyes are closed because the beeps say so. Asked for before the watch has
     * started, the calibration comes first */
    const bool measuring = s_calibrating && (!s_trip || (s_calib.phase != CALIB_WAIT_FACE && s_calib.phase != CALIB_PAUSE));
    if (s_auto_ok && !measuring && a->face && a->eye_ok && !a->broken && pf.use_eyes) {
        auto_step(&pose, a->p_closed, event->at_ms);
    }
    const posture_class_t pc = pf.cls;
    if (s_monitoring && a->face && !a->broken && pf.use_eyes && pc != POSTURE_AWAY) {
        /* feature 008: the face zoom may enlarge a face here, and only here */
        bringup_camera_set_driver_place(s_posture_ok && s_posture.known[0].valid, a->eye_cx, a->eye_cy, a->eye_dist_px);
    }
    s_win.away += pc == POSTURE_AWAY;
    s_win.nod += pc == POSTURE_NOD;
    s_win.other += !pf.use_eyes;
    /* D-028: another person's face is no face, or one without readable eyes while the driver's alarm runs */
    const eye_frame_t f = {a->broken, a->face && pf.face, a->eye_ok && pf.use_eyes, a->p_closed, pc == POSTURE_AWAY};
    const uint32_t cancels_before = s_decision.cancels;
    const uint32_t expiries_before = s_decision.away_hold_expiries;
    const eye_out_t out = eye_decision_frame(&s_decision, &f, event->at_ms);
    if (out != EYE_OUT_NONE) {
        /* before the watch starts, and while a calibration attempt measures, only NO_FACE and camera faults reach the
         * alert: no eye alarm */
        const bool forward = s_monitoring || (out != EYE_OUT_OPEN && out != EYE_OUT_CLOSED);
        /* D-026: a readable face during the calibration is reported as OPEN, whatever the eyes do: it ends a
         * NO_FACE or face-lost phase, so the calibration cues can be heard */
        post_obs(forward ? out : EYE_OUT_OPEN);
        ESP_LOGI(TAG, "EYE_DECISION obs=%s p=%.2f pl=%.2f pr=%.2f face=%d d=%.0f cx=%.0f cy=%.0f pit=%.2f roll=%.0f yaw=%.2f pose=%s cancel=%d expired=%d forwarded=%d at_ms=%llu",
                 eye_out_name(out), (double)a->p_closed, (double)a->p_left, (double)a->p_right, a->face ? 1 : 0,
                 (double)a->eye_dist_px, (double)a->eye_cx, (double)a->eye_cy, (double)a->pitch, (double)a->roll_deg,
                 (double)a->yaw, posture_class_name(pc), s_decision.cancels != cancels_before ? 1 : 0,
                 s_decision.away_hold_expiries != expiries_before ? 1 : 0, forward ? 1 : 0,
                 (unsigned long long)event->at_ms);
    }
    if (s_monitoring && s_drowsy_on) {
        drowsy_step(a, &pf, out, s_decision.cancels != cancels_before,
                    s_decision.away_hold_expiries != expiries_before, event->at_ms);
    }
    live_line(a, &pf, event->at_ms);
    /* feature 010: the same numbers, once a second, into the flash */
    const trip_frame_t tf = {a->face && !a->broken, a->eye_ok, s_decision.eye == EYE_STATE_CLOSED, pc == POSTURE_AWAY, a->p_closed,
                             a->p_yawn, a->eye_dist_px, a->eye_cx, a->eye_cy, a->yaw, (uint8_t)alert_service_phase(),
                             (uint8_t)s_drowsy_last.level, s_monitoring};
    trip_service_frame(&tf, event->at_ms);
}

void detect_service_camera_recovered(uint64_t at_ms)
{
    /* the camera was restarted: forget the old eye state and any garbled-frame run, keep the threshold */
    const eye_decision_config_t k = s_decision.config;
    eye_decision_init(&s_decision, &k, at_ms);
    (void)alert_service_take_calibrate_request(); /* D-028: a button held during the fault was for the sound */
    if (s_drowsy_on) {
        drowsy_eye_opened(&s_drowsy, at_ms, true); /* a closure cut by the restart is not a measurement */
    }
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
    ESP_LOGI(TAG, "DETECT_STATE monitoring=%d calib=%s thr=%.3f away=%u nod=%u other=%u learned=%u cancels=%u expired=%u at_ms=%llu",
             s_monitoring ? 1 : 0, s_calibrating ? eye_calib_phase_name(s_calib.phase) : (s_trip ? "DONE" : "START"),
             (double)s_decision.config.closed_thr, s_win.away,
             s_win.nod, s_win.other, (unsigned)s_posture.learned, (unsigned)s_decision.cancels,
             (unsigned)s_decision.away_hold_expiries, (unsigned long long)at_ms);
    if (s_drowsy_on) {
        const drowsy_advice_t *d = &s_drowsy_last;
        ESP_LOGI(TAG, "DROWSY_STATE level=%d reasons=0x%02x perclos=%.3f base=%.3f perclos_off=%d coverage=%.2f long=%u micro=%u drive_s=%llu rests=%u at_ms=%llu",
                 d->level, (unsigned)d->reasons, (double)d->perclos, (double)s_drowsy.base_perclos,
                 s_drowsy.perclos_off ? 1 : 0, (double)d->coverage, (unsigned)d->long_count, (unsigned)d->micro_count,
                 (unsigned long long)(d->drive_ms / 1000U), (unsigned)s_drowsy.rests, (unsigned long long)at_ms);
    }
    s_win.frames = 0U;
    s_win.analyzed = 0U;
    s_win.face = 0U;
    s_win.eye_ok = 0U;
    s_win.broken = 0U;
    s_win.away = 0U;
    s_win.nod = 0U;
    s_win.other = 0U;
    s_win.ms_sum = 0.0f;
    s_win.ms_max = 0.0f;
    s_win.start_ms = at_ms;
}
