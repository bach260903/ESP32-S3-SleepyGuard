/* Feature 004, D-019: two-state eye calibration. See include/eye_calib.h. */
#include "eye_calib.h"

#include <stddef.h>
#include <string.h>

#define CALIB_ABSENT_MS 5000U /* no readable eyes this long: whoever comes next starts a new wait */
#define CALIB_MIN_HYST 0.02f

bool eye_calib_config_valid(const eye_calib_config_t *k)
{
    if (k == NULL) return false;
    if (k->open_settle_ms >= k->open_ms || k->closed_settle_ms >= k->closed_ms) return false;
    if (k->min_open_frames == 0U || k->min_open_frames > EYE_CALIB_MAX_OPEN) return false;
    if (k->min_closed_frames == 0U || k->min_closed_frames > EYE_CALIB_MAX_CLOSED) return false;
    if (!(k->thr_min > 0.0f && k->thr_min < k->thr_max && k->thr_max < 1.0f)) return false;
    if (!(k->default_thr >= k->thr_min && k->default_thr <= k->thr_max)) return false;
    if (!(k->min_separation > 0.0f && k->min_separation < 1.0f)) return false;
    if (!(k->max_open > 0.0f && k->max_open <= 1.0f)) return false;
    if (!(k->fallback_margin >= 0.0f && k->fallback_margin < 1.0f)) return false;
    if (!(k->fallback_min > 0.0f && k->fallback_min <= k->thr_max)) return false;
    if (k->steady_gap_ms >= k->face_steady_ms || k->wait_ms <= k->face_steady_ms) return false;
    if (!(k->max_hyst >= CALIB_MIN_HYST && k->max_hyst < k->thr_min)) return false;
    if (!(k->at > 0.0f && k->at < 1.0f)) return false;
    return k->max_attempts > 0U;
}

static void begin_attempt(eye_calib_t *c, uint64_t at_ms)
{
    c->phase = CALIB_WAIT_FACE;
    c->phase_ms = at_ms;
    c->steady = false;
    c->present = false;
    c->n_open = 0U;
    c->n_closed = 0U;
    c->n_pose = 0U;
}

void eye_calib_init(eye_calib_t *c, const eye_calib_config_t *config, uint64_t now_ms)
{
    memset(c, 0, sizeof(*c));
    c->config = *config;
    c->last_ms = now_ms;
    c->threshold = config->default_thr;
    c->hyst = config->max_hyst;
    c->fail_reason = "none";
    begin_attempt(c, now_ms);
}

void eye_calib_restart(eye_calib_t *c, bool keep, uint64_t now_ms)
{
    const eye_calib_config_t k = c->config;
    const uint64_t last = now_ms > c->last_ms ? now_ms : c->last_ms;
    eye_calib_init(c, &k, last);
    c->redo = keep;
}

/* s = the n values of v in rising order (insertion sort, n <= EYE_CALIB_MAX_OPEN) */
static void sorted_copy(float *s, const float *v, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++) {
        float x = v[i];
        uint32_t j = i;
        while (j > 0U && s[j - 1U] > x) {
            s[j] = s[j - 1U];
            j--;
        }
        s[j] = x;
    }
}

/* median of n values (n > 0) */
static float median(const float *v, uint32_t n)
{
    float s[EYE_CALIB_MAX_OPEN];
    sorted_copy(s, v, n);
    return (n % 2U) ? s[n / 2U] : 0.5f * (s[n / 2U - 1U] + s[n / 2U]);
}

/* the value that 90 % of the n values (n > 0) do not exceed */
static float p90(const float *v, uint32_t n)
{
    float s[EYE_CALIB_MAX_OPEN];
    sorted_copy(s, v, n);
    const uint32_t i = (9U * n) / 10U;
    return s[i < n ? i : n - 1U];
}

/* D-028: the way back to OPEN lies between the threshold and the open eyes, else a blink would never end */
static float fit_hyst(const eye_calib_config_t *k, float thr, float open_level)
{
    const float half = 0.5f * (thr - open_level);
    return half >= k->max_hyst ? k->max_hyst : (half > CALIB_MIN_HYST ? half : CALIB_MIN_HYST);
}

/* D-025: nobody closed the eyes on cue (or the model did not see it): the open eyes of this driver say
 * more than a fixed threshold */
static void give_up(eye_calib_t *c)
{
    const eye_calib_config_t *k = &c->config;
    c->used_default = true;
    c->threshold = k->default_thr;
    c->hyst = k->max_hyst;
    c->used_fallback = c->have_open && k->fallback_margin > 0.0f;
    if (c->used_fallback) {
        const float thr = c->best_open_p90 + k->fallback_margin;
        c->threshold = thr < k->fallback_min ? k->fallback_min : (thr > k->thr_max ? k->thr_max : thr);
        c->hyst = fit_hyst(k, c->threshold, c->best_open_p90);
    }
}

static eye_calib_event_t finish_attempt(eye_calib_t *c, uint64_t at_ms)
{
    const eye_calib_config_t *k = &c->config;
    c->attempt++;
    c->median_open = c->n_open ? median(c->open_p, c->n_open) : 0.0f;
    c->median_closed = c->n_closed ? median(c->closed_p, c->n_closed) : 0.0f;
    /* D-020: the posture baseline comes from the open phase, also when the closed phase failed */
    if (c->n_pose >= k->min_open_frames) {
        posture_baseline_t b;
        if (posture_baseline_from(c->pose, c->n_pose, &b)) {
            c->posture = b;
        }
    }
    if (c->n_open >= k->min_open_frames && (!c->have_open || c->median_open < c->best_open_median)) {
        c->have_open = true;
        c->best_open_median = c->median_open;
        c->best_open_p90 = p90(c->open_p, c->n_open);
    }
    const char *reason = NULL;
    if (c->n_open < k->min_open_frames) {
        reason = "open_frames";
    } else if (c->n_closed < k->min_closed_frames) {
        reason = "closed_frames";
    } else if (c->median_open > k->max_open) {
        reason = "open_high"; /* D-025: the eyes were not open, or cannot be read: a midpoint means nothing */
    } else if (c->median_closed - c->median_open < k->min_separation) {
        reason = "separation";
    }
    c->phase_ms = at_ms;
    if (reason == NULL) {
        float thr = c->median_open + k->at * (c->median_closed - c->median_open);
        thr = thr < k->thr_min ? k->thr_min : (thr > k->thr_max ? k->thr_max : thr);
        c->threshold = thr;
        c->hyst = fit_hyst(k, thr, c->median_open);
        c->used_default = false;
        c->used_fallback = false;
        c->phase = CALIB_GRACE;
        return CALIB_EV_CUE_DONE;
    }
    c->fail_reason = reason;
    if (c->attempt >= k->max_attempts && c->redo) {
        c->phase = CALIB_DONE;
        return CALIB_EV_KEEP;
    }
    if (c->attempt >= k->max_attempts) {
        give_up(c);
        c->phase = CALIB_GRACE;
        return CALIB_EV_DEFAULT;
    }
    c->phase = CALIB_PAUSE;
    return CALIB_EV_CUE_FAIL;
}

void eye_calib_posture(eye_calib_t *c, const posture_t *pose, uint64_t at_ms)
{
    if (c == NULL || pose == NULL || c->phase != CALIB_OPEN || at_ms < c->phase_ms) return;
    if (at_ms - c->phase_ms < c->config.open_settle_ms || at_ms - c->phase_ms >= c->config.open_ms) return;
    if (pose->d <= 0.0f || c->n_pose >= EYE_CALIB_MAX_OPEN) return;
    c->pose[c->n_pose++] = *pose;
}

/* waits until the eyes are readable for face_steady_ms, short gaps allowed: a weak detection gives a frame here
 * and there, and must neither start the clock again each time nor wait for ever */
static eye_calib_event_t wait_face(eye_calib_t *c, bool eye_ok, uint64_t at_ms)
{
    const eye_calib_config_t *k = &c->config;
    if (eye_ok) {
        if (!c->present || at_ms - c->seen_ms > CALIB_ABSENT_MS) {
            c->present = true;
            c->present_since_ms = at_ms;
            c->steady = false;
        }
        if (!c->steady || at_ms - c->seen_ms > k->steady_gap_ms) {
            c->steady = true;
            c->steady_since_ms = at_ms;
        }
        c->seen_ms = at_ms;
        if (at_ms - c->steady_since_ms >= k->face_steady_ms) {
            c->phase = CALIB_OPEN;
            c->phase_ms = at_ms;
            return CALIB_EV_CUE_OPEN;
        }
    }
    if (c->redo) {
        if (at_ms - c->phase_ms < k->wait_ms) return CALIB_EV_NONE;
        c->fail_reason = "unsteady";
        c->phase = CALIB_DONE;
        return CALIB_EV_KEEP;
    }
    if (!eye_ok || at_ms - c->present_since_ms < k->wait_ms) return CALIB_EV_NONE;
    c->fail_reason = "unsteady";
    give_up(c);
    c->phase = CALIB_GRACE;
    c->phase_ms = at_ms;
    return CALIB_EV_DEFAULT;
}

eye_calib_event_t eye_calib_frame(eye_calib_t *c, bool eye_ok, float p, uint64_t at_ms)
{
    if (c == NULL || at_ms < c->last_ms) return CALIB_EV_NONE;
    c->last_ms = at_ms;
    const eye_calib_config_t *k = &c->config;
    const uint64_t in_phase = at_ms - c->phase_ms;

    if (c->phase == CALIB_PAUSE) {
        if (in_phase < k->retry_pause_ms) return CALIB_EV_NONE;
        begin_attempt(c, at_ms); /* this frame already counts towards a steady face */
    }
    switch (c->phase) {
    case CALIB_WAIT_FACE:
        return wait_face(c, eye_ok, at_ms);
    case CALIB_OPEN:
        if (in_phase >= k->open_ms) {
            c->phase = CALIB_CLOSED;
            c->phase_ms = at_ms;
            return CALIB_EV_CUE_CLOSE;
        }
        if (eye_ok && in_phase >= k->open_settle_ms && c->n_open < EYE_CALIB_MAX_OPEN) {
            c->open_p[c->n_open++] = p;
        }
        return CALIB_EV_NONE;
    case CALIB_CLOSED:
        if (in_phase >= k->closed_ms) return finish_attempt(c, at_ms);
        if (eye_ok && in_phase >= k->closed_settle_ms && c->n_closed < EYE_CALIB_MAX_CLOSED) {
            c->closed_p[c->n_closed++] = p;
        }
        return CALIB_EV_NONE;
    case CALIB_GRACE:
        if (in_phase < k->grace_ms) return CALIB_EV_NONE;
        c->phase = CALIB_DONE;
        return CALIB_EV_MONITOR;
    default:
        return CALIB_EV_NONE;
    }
}

bool eye_calib_done(const eye_calib_t *c)
{
    return c->phase == CALIB_DONE;
}

const char *eye_calib_event_name(eye_calib_event_t ev)
{
    switch (ev) {
    case CALIB_EV_NONE: return "NONE";
    case CALIB_EV_CUE_OPEN: return "CUE_OPEN";
    case CALIB_EV_CUE_CLOSE: return "CUE_CLOSE";
    case CALIB_EV_CUE_DONE: return "CUE_DONE";
    case CALIB_EV_CUE_FAIL: return "CUE_FAIL";
    case CALIB_EV_DEFAULT: return "DEFAULT";
    case CALIB_EV_MONITOR: return "MONITOR";
    case CALIB_EV_KEEP: return "KEEP";
    }
    return "UNKNOWN";
}

const char *eye_calib_phase_name(eye_calib_phase_t phase)
{
    switch (phase) {
    case CALIB_WAIT_FACE: return "WAIT_FACE";
    case CALIB_OPEN: return "OPEN";
    case CALIB_CLOSED: return "CLOSED";
    case CALIB_PAUSE: return "PAUSE";
    case CALIB_GRACE: return "GRACE";
    case CALIB_DONE: return "DONE";
    }
    return "UNKNOWN";
}
