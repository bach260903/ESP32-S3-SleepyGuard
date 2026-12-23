/* Feature 004: per-frame face/eye results -> alert observations. See include/eye_decision.h. */
#include "eye_decision.h"

#define EYE_HOLD_FORGET_MS 60000U /* D-020: a hold is forgotten after the face has been gone this long */
#define EYE_FULL_HYST 0.075f      /* D-028: below this one open reading does not end a closure */

#include <stddef.h>

bool eye_decision_config_valid(const eye_decision_config_t *config)
{
    if (config == NULL) return false;
    if (!(config->closed_thr > 0.0f && config->closed_thr <= 1.0f)) return false;
    if (!(config->hyst >= 0.0f && config->hyst < config->closed_thr)) return false;
    if (config->face_lost_ms == 0U || config->broken_run_fault == 0U || config->broken_clear_ms == 0U) return false;
    /* D-020: with the gate on, the hold must end, and only after the cancel window */
    if (config->away_cancel_ms > 0U && config->away_hold_ms <= config->away_cancel_ms) return false;
    return true;
}

void eye_decision_init(eye_decision_t *d, const eye_decision_config_t *config, uint64_t now_ms)
{
    d->config = *config;
    d->eye = EYE_STATE_UNKNOWN;
    d->closed_since_ms = now_ms;
    d->closed_no_cancel = false;
    d->holding = false;
    d->hold_since_ms = now_ms;
    d->away_cancels = 0U;
    d->away_hold_expiries = 0U;
    d->last_ms = now_ms;
    d->face_seen_ms = now_ms;
    d->no_face_sent = false;
    d->open_run = 0U;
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
    d->holding = false;
    d->closed_no_cancel = false;
    d->face_seen_ms = at_ms;
    d->no_face_sent = false;
    return EYE_OUT_RECOVERED;
}

static eye_out_t eye_change(eye_decision_t *d, float p, uint64_t at_ms)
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
    d->closed_no_cancel = false;
    if (next == EYE_STATE_CLOSED) {
        d->closed_since_ms = at_ms;
        return EYE_OUT_CLOSED;
    }
    return EYE_OUT_OPEN;
}

/* D-020: the body has left the driving posture (looking down at a phone, leaning). Eyes that look closed
 * there are held back instead of starting a closure, and a closure younger than away_cancel_ms (the eyes
 * lowered just before the body moved) is cancelled into the hold, which keeps its start. The hold ends
 * only with an open reading; after away_hold_ms it becomes a closure that is not cancelled. A closure
 * that already lasted away_cancel_ms (eyes closed before the head moved) keeps counting, and open eyes
 * are always reported. So looking down can delay an alarm by at most away_hold_ms, never suppress it. */
static eye_out_t away_frame(eye_decision_t *d, float p, uint64_t at_ms)
{
    const float open_below = d->config.closed_thr - d->config.hyst;
    if (d->eye == EYE_STATE_CLOSED) {
        if (p < open_below) {
            /* the eyes opened: a plain OPEN, not a cancel (a blink that ends on an away frame) */
            d->eye = EYE_STATE_OPEN;
            d->closed_no_cancel = false;
            return EYE_OUT_OPEN;
        }
        if (!d->closed_no_cancel && at_ms - d->closed_since_ms < d->config.away_cancel_ms) {
            const uint64_t start =
                d->holding && d->hold_since_ms < d->closed_since_ms ? d->hold_since_ms : d->closed_since_ms;
            if (at_ms - start < d->config.away_hold_ms) {
                d->eye = EYE_STATE_OPEN;
                d->holding = true;
                d->hold_since_ms = start;
                if (d->away_cancels < UINT32_MAX) d->away_cancels++;
                return EYE_OUT_OPEN;
            }
            d->closed_no_cancel = true; /* the eyes have looked closed for the whole hold: keep it */
            d->holding = false;
            if (d->away_hold_expiries < UINT32_MAX) d->away_hold_expiries++;
        }
        return EYE_OUT_NONE;
    }
    if (p >= d->config.closed_thr) {
        if (!d->holding) {
            d->holding = true;
            d->hold_since_ms = at_ms;
        }
        if (at_ms - d->hold_since_ms < d->config.away_hold_ms) return EYE_OUT_NONE;
        d->holding = false;
        d->eye = EYE_STATE_CLOSED;
        d->closed_since_ms = at_ms;
        d->closed_no_cancel = true;
        if (d->away_hold_expiries < UINT32_MAX) d->away_hold_expiries++;
        return EYE_OUT_CLOSED;
    }
    if (p < open_below && d->eye != EYE_STATE_OPEN) {
        d->eye = EYE_STATE_OPEN;
        return EYE_OUT_OPEN;
    }
    return EYE_OUT_NONE;
}

/* D-020: a hold that has run out becomes a closure on any frame: eyes unreadable, a reading in the
 * hysteresis band, a posture flicker or a short face gap cannot stretch it, only an open reading ends it */
static bool hold_expired(const eye_decision_t *d, uint64_t at_ms)
{
    return d->config.away_cancel_ms > 0U && d->holding && d->eye != EYE_STATE_CLOSED &&
           at_ms - d->hold_since_ms >= d->config.away_hold_ms;
}

static eye_out_t hold_to_closed(eye_decision_t *d, uint64_t at_ms)
{
    d->holding = false;
    d->eye = EYE_STATE_CLOSED;
    d->closed_since_ms = at_ms;
    d->closed_no_cancel = true;
    if (d->away_hold_expiries < UINT32_MAX) d->away_hold_expiries++;
    return EYE_OUT_CLOSED;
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
            d->closed_no_cancel = false;
            return EYE_OUT_NO_FACE;     /* a hold is kept: the face may come back with the eyes still closed */
        }
        if (!d->no_face_sent && hold_expired(d, at_ms)) return hold_to_closed(d, at_ms);
        if (d->no_face_sent && d->holding && at_ms - d->face_seen_ms >= EYE_HOLD_FORGET_MS) {
            d->holding = false; /* gone a long time: a returning driver starts a fresh hold */
        }
        return EYE_OUT_NONE;
    }

    d->face_seen_ms = at_ms;
    d->no_face_sent = false;
    if (!frame->eye_ok) {
        if (hold_expired(d, at_ms)) return hold_to_closed(d, at_ms);
        return EYE_OUT_NONE; /* face but eyes unreadable: hold the last state */
    }
    /* D-028: with a small hysteresis the first open reading of a closure or a hold is taken as "no news" (a value
     * inside the band); the second one in a row is open */
    const float open_below = eye_decision_open_below(d);
    float p = frame->p_closed;
    d->open_run = p < open_below ? d->open_run + 1U : 0U;
    if (d->open_run == 1U && d->config.hyst < EYE_FULL_HYST && (d->eye == EYE_STATE_CLOSED || d->holding)) {
        p = open_below;
    }
    if (d->config.away_cancel_ms > 0U) {
        if (p < open_below) {
            d->holding = false; /* an open reading ends a hold, in any posture */
        } else if (hold_expired(d, at_ms)) {
            return hold_to_closed(d, at_ms);
        }
        if (frame->away) return away_frame(d, p, at_ms);
    }
    return eye_change(d, p, at_ms);
}

float eye_decision_open_below(const eye_decision_t *d)
{
    return d->config.closed_thr - d->config.hyst;
}

uint32_t eye_decision_closed_ms(const eye_decision_t *d, uint64_t at_ms)
{
    if (d->eye != EYE_STATE_CLOSED || at_ms <= d->closed_since_ms) return 0U;
    const uint64_t ms = at_ms - d->closed_since_ms;
    return ms < UINT32_MAX ? (uint32_t)ms : UINT32_MAX;
}

bool eye_decision_set_threshold(eye_decision_t *d, float closed_thr)
{
    return d != NULL && eye_decision_set_levels(d, closed_thr, d->config.hyst);
}

bool eye_decision_adjust(eye_decision_t *d, float closed_thr, float hyst)
{
    if (d == NULL) return false;
    eye_decision_config_t k = d->config;
    k.closed_thr = closed_thr;
    k.hyst = hyst;
    if (!eye_decision_config_valid(&k)) return false;
    d->config = k;
    return true;
}

bool eye_decision_set_levels(eye_decision_t *d, float closed_thr, float hyst)
{
    if (!eye_decision_adjust(d, closed_thr, hyst)) return false;
    d->eye = EYE_STATE_UNKNOWN; /* the next readable frame reports the eye state under the new threshold */
    d->holding = false;
    d->closed_no_cancel = false;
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
