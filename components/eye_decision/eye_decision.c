/* Feature 004: per-frame face/eye results -> alert observations. See include/eye_decision.h. */
#include "eye_decision.h"

#include <stddef.h>

bool eye_decision_config_valid(const eye_decision_config_t *config)
{
    if (config == NULL) return false;
    if (!(config->closed_thr > 0.0f && config->closed_thr <= 1.0f)) return false;
    if (!(config->hyst >= 0.0f && config->hyst < config->closed_thr)) return false;
    if (config->face_lost_ms == 0U || config->broken_run_fault == 0U || config->broken_clear_ms == 0U) return false;
    return true;
}

void eye_decision_init(eye_decision_t *d, const eye_decision_config_t *config, uint64_t now_ms)
{
    d->config = *config;
    d->eye = EYE_STATE_UNKNOWN;
    d->last_ms = now_ms;
    d->face_seen_ms = now_ms;
    d->no_face_sent = false;
    d->broken_run = 0U;
    d->garbled_fault = false;
    d->clean_counting = false;
    d->clean_since_ms = now_ms;
}

static eye_out_t garbled_frame(eye_decision_t *d)
{
    d->clean_counting = false;
    if (d->garbled_fault) return EYE_OUT_NONE;
    if (d->broken_run < UINT32_MAX) d->broken_run++;
    if (d->broken_run >= d->config.broken_run_fault) {
        d->garbled_fault = true;
        return EYE_OUT_FAULT_GARBLED;
    }
    return EYE_OUT_NONE; /* a few broken frames are just dropped */
}

static eye_out_t clean_during_fault(eye_decision_t *d, uint64_t at_ms)
{
    if (!d->clean_counting) {
        d->clean_counting = true;
        d->clean_since_ms = at_ms;
        return EYE_OUT_NONE;
    }
    if (at_ms - d->clean_since_ms < d->config.broken_clear_ms) return EYE_OUT_NONE;
    /* recovered: start the eye decision afresh so the alert logic gets a new observation */
    d->garbled_fault = false;
    d->clean_counting = false;
    d->broken_run = 0U;
    d->eye = EYE_STATE_UNKNOWN;
    d->face_seen_ms = at_ms;
    d->no_face_sent = false;
    return EYE_OUT_RECOVERED;
}

static eye_out_t eye_change(eye_decision_t *d, float p)
{
    const float open_below = d->config.closed_thr - d->config.hyst;
    eye_state_t next = d->eye;
    if (p >= d->config.closed_thr) {
        next = EYE_STATE_CLOSED;
    } else if (p < open_below) {
        next = EYE_STATE_OPEN;
    } else if (d->eye == EYE_STATE_UNKNOWN) {
        return EYE_OUT_NONE; /* inside the hysteresis band with no state yet: wait */
    }
    if (next == d->eye) return EYE_OUT_NONE;
    d->eye = next;
    return next == EYE_STATE_CLOSED ? EYE_OUT_CLOSED : EYE_OUT_OPEN;
}

eye_out_t eye_decision_frame(eye_decision_t *d, const eye_frame_t *frame, uint64_t at_ms)
{
    if (d == NULL || frame == NULL || at_ms < d->last_ms) return EYE_OUT_NONE;
    d->last_ms = at_ms;

    if (frame->broken) return garbled_frame(d);
    d->broken_run = 0U;
    if (d->garbled_fault) return clean_during_fault(d, at_ms);

    if (!frame->face) {
        if (!d->no_face_sent && at_ms - d->face_seen_ms >= d->config.face_lost_ms) {
            d->no_face_sent = true;
            d->eye = EYE_STATE_UNKNOWN; /* the next face must send a fresh OPEN or CLOSED */
            return EYE_OUT_NO_FACE;
        }
        return EYE_OUT_NONE;
    }

    d->face_seen_ms = at_ms;
    d->no_face_sent = false;
    if (!frame->eye_ok) return EYE_OUT_NONE; /* face but eyes unreadable: hold the last state */
    return eye_change(d, frame->p_closed);
}

bool eye_decision_set_threshold(eye_decision_t *d, float closed_thr)
{
    if (d == NULL) return false;
    eye_decision_config_t k = d->config;
    k.closed_thr = closed_thr;
    if (!eye_decision_config_valid(&k)) return false;
    d->config = k;
    d->eye = EYE_STATE_UNKNOWN; /* the next readable frame reports the eye state under the new threshold */
    return true;
}

const char *eye_out_name(eye_out_t out)
{
    switch (out) {
    case EYE_OUT_NONE: return "NONE";
    case EYE_OUT_OPEN: return "OPEN";
    case EYE_OUT_CLOSED: return "CLOSED";
    case EYE_OUT_NO_FACE: return "NO_FACE";
    case EYE_OUT_FAULT_GARBLED: return "CAMERA_FAULT";
    case EYE_OUT_RECOVERED: return "CAMERA_RECOVERED";
    }
    return "UNKNOWN";
}
