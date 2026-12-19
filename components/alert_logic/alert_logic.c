/* Feature 002 alert state machine (see alert_logic.h and specs/002-buzzer-state-controller);
 * feature 004 adds the D-018 face-lost pattern. */
#include "alert_logic.h"

#include <stddef.h>

/* ---- output patterns (research R3), all relative to the phase entry time ---- */
#define SUSPECT_PERIOD_MS 1000U /* buzzer and LED: 100 ms on every 1000 ms */
#define SUSPECT_ON_MS 100U
#define ALARM_HALF_MS 200U       /* 200 ms on / 200 ms off */
#define ALARM_ESCALATE_MS 3000U  /* D-021: after 3 s of ALARM the pattern gets denser: 400 ms on / 100 ms off */
#define ALARM_HARD_ON_MS 400U
#define ALARM_HARD_PERIOD_MS 500U
#define FAULT_PULSE_MS 100U      /* three 100 ms pulses, 100 ms apart, every fault_repeat_ms */
#define FAULT_PULSES 3U
#define NO_FACE_PERIOD_MS 2000U  /* LED: slow single flash */
#define NO_FACE_ON_MS 200U
#define FACE_LOST_HALF_MS 500U   /* D-018: 500 ms on / 500 ms off, buzzer and LED */

bool alert_config_valid(const alert_config_t *config)
{
    return config != NULL && config->suspect_ms > 0U && config->alarm_ms > config->suspect_ms &&
           config->fault_repeat_ms > 0U && config->tick_ms > 0U && config->tick_ms <= 50U;
}

void alert_init(alert_state_t *state, const alert_config_t *config, uint64_t now_ms)
{
    state->config = *config;
    state->phase = ALERT_PHASE_AWAKE;
    state->closed = false;
    state->closed_since_ms = 0U;
    state->muted_episode = false;
    state->alarm_timed_out = false;
    state->lost_during_alert = false;
    state->entered_ms = now_ms;
    state->last_ms = now_ms;
    state->fault_code = NULL;
    state->last_cause = NULL;
    state->fault_source = ALERT_SRC_CAMERA;
}

static void no_change(const alert_state_t *state, alert_transition_t *t)
{
    t->changed = false;
    t->from = state->phase;
    t->to = state->phase;
    t->reason = "none";
}

static void enter(alert_state_t *state, alert_phase_t to, uint64_t at_ms, const char *reason, alert_transition_t *t)
{
    t->from = state->phase;
    t->to = to;
    t->reason = reason;
    t->changed = state->phase != to;
    if (t->changed) {
        state->phase = to;
        state->entered_ms = at_ms;
    }
}

/* Deadlines at now_ms: closure escalation (straight to ALARM when both are due), the D-018 face-lost
 * pattern, and the alarm_max_ms cap of both sounding phases. */
static void deadlines(alert_state_t *state, uint64_t now_ms, alert_transition_t *t)
{
    no_change(state, t);
    if (now_ms < state->entered_ms) {
        return;
    }
    if (state->phase == ALERT_PHASE_NO_FACE) {
        if (state->lost_during_alert && state->config.face_lost_alarm_ms > 0U &&
            now_ms - state->entered_ms >= state->config.face_lost_alarm_ms) {
            enter(state, ALERT_PHASE_FACE_LOST_ALARM, now_ms, "face_lost_after_closed", t);
        }
    } else if (state->closed && now_ms >= state->closed_since_ms) {
        const uint64_t closed_for = now_ms - state->closed_since_ms;
        if (closed_for >= state->config.alarm_ms && state->phase != ALERT_PHASE_ALARM) {
            enter(state, ALERT_PHASE_ALARM, now_ms, "closed_alarm_ms", t);
        } else if (closed_for >= state->config.suspect_ms && state->phase == ALERT_PHASE_AWAKE) {
            enter(state, ALERT_PHASE_SUSPECT, now_ms, "closed_suspect_ms", t);
        }
    }
    /* each sounding phase sounds at most alarm_max_ms, then stops by itself (LED keeps flashing) */
    if ((state->phase == ALERT_PHASE_ALARM || state->phase == ALERT_PHASE_FACE_LOST_ALARM) &&
        state->config.alarm_max_ms > 0U && !state->alarm_timed_out &&
        now_ms - state->entered_ms >= state->config.alarm_max_ms) {
        state->alarm_timed_out = true;
    }
}

static bool is_face_lost_phase(alert_phase_t phase)
{
    return phase == ALERT_PHASE_NO_FACE || phase == ALERT_PHASE_FACE_LOST_ALARM;
}

static bool is_alert_phase(alert_phase_t phase)
{
    return phase == ALERT_PHASE_SUSPECT || phase == ALERT_PHASE_ALARM;
}

alert_result_t alert_observe(alert_state_t *state, const alert_observation_t *obs, alert_transition_t *transition)
{
    alert_transition_t t;
    no_change(state, &t);
    *transition = t;
    if (obs->at_ms < state->last_ms) {
        return ALERT_REJECTED_TIME;
    }
    if (obs->source != ALERT_SRC_MOCK_SERIAL && obs->source != ALERT_SRC_CAMERA && obs->source != ALERT_SRC_BUTTON) {
        return ALERT_REJECTED_INVALID;
    }
    const uint64_t at = obs->at_ms;
    /* camera fault has priority: eye and face events cannot create an alarm or clear it */
    if (state->phase == ALERT_PHASE_CAMERA_FAULT &&
        (obs->kind == ALERT_OBS_OPEN || obs->kind == ALERT_OBS_CLOSED || obs->kind == ALERT_OBS_NO_FACE)) {
        state->last_ms = at;
        return ALERT_ACCEPTED;
    }
    switch (obs->kind) {
    case ALERT_OBS_OPEN:
        state->last_ms = at;
        state->closed = false;
        state->muted_episode = false;
        state->alarm_timed_out = false;
        state->lost_during_alert = false;
        enter(state, ALERT_PHASE_AWAKE, at, "eye_open", &t);
        break;
    case ALERT_OBS_CLOSED:
        state->last_ms = at;
        if (!state->closed) {
            state->closed = true;
            state->closed_since_ms = at;
            state->alarm_timed_out = false;
        }
        if (is_face_lost_phase(state->phase)) {
            /* face back with eyes closed: a new episode counted from this event */
            state->muted_episode = false;
            state->lost_during_alert = false;
            enter(state, ALERT_PHASE_AWAKE, at, "closed_after_no_face", &t);
            alert_transition_t d;
            deadlines(state, at, &d);
            if (d.changed) {
                t.to = d.to;
                t.reason = d.reason;
            }
        } else {
            deadlines(state, at, &t);
        }
        break;
    case ALERT_OBS_ACK:
        state->last_ms = at;
        if (is_alert_phase(state->phase) || state->phase == ALERT_PHASE_CAMERA_FAULT ||
            state->phase == ALERT_PHASE_FACE_LOST_ALARM) {
            state->muted_episode = true;
        }
        break;
    case ALERT_OBS_CAMERA_FAULT:
        if (obs->fault_code == NULL || obs->fault_code[0] == '\0') {
            return ALERT_REJECTED_INVALID;
        }
        state->last_ms = at;
        if (state->phase != ALERT_PHASE_CAMERA_FAULT) {
            /* new fault episode: drop the closure, unmute, start the error pattern now */
            state->closed = false;
            state->muted_episode = false;
            state->alarm_timed_out = false;
            state->lost_during_alert = false;
            state->fault_source = obs->source;
            enter(state, ALERT_PHASE_CAMERA_FAULT, at, "camera_fault", &t);
        } else if (obs->source == ALERT_SRC_CAMERA) {
            state->fault_source = ALERT_SRC_CAMERA; /* a real fault takes over a bench fault */
        }
        state->fault_code = obs->fault_code;
        state->last_cause = obs->cause != NULL && obs->cause[0] != '\0' ? obs->cause : obs->fault_code;
        break;
    case ALERT_OBS_CAMERA_RECOVERED:
        if (state->phase != ALERT_PHASE_CAMERA_FAULT) {
            return ALERT_REJECTED_STATE;
        }
        if (obs->source != ALERT_SRC_CAMERA && state->fault_source == ALERT_SRC_CAMERA) {
            return ALERT_REJECTED_SOURCE;
        }
        state->last_ms = at;
        state->closed = false;
        state->muted_episode = false;
        state->alarm_timed_out = false;
        state->fault_code = NULL;
        state->last_cause = NULL;
        state->lost_during_alert = false;
        enter(state, ALERT_PHASE_AWAKE, at, "camera_recovered", &t);
        break;
    case ALERT_OBS_NO_FACE:
        /* no face is neither open nor closed: stop the closure and the alarm, own phase */
        state->last_ms = at;
        if (is_face_lost_phase(state->phase)) {
            break; /* the same loss continues */
        }
        /* D-018: a loss during a closure alert that still had sound left gets its own pattern later */
        state->lost_during_alert = is_alert_phase(state->phase) && !state->muted_episode && !state->alarm_timed_out;
        state->closed = false;
        state->muted_episode = false;
        state->alarm_timed_out = false;
        enter(state, ALERT_PHASE_NO_FACE, at, "face_lost", &t);
        break;
    default:
        return ALERT_REJECTED_INVALID;
    }
    *transition = t;
    return ALERT_ACCEPTED;
}

alert_transition_t alert_tick(alert_state_t *state, uint64_t now_ms)
{
    alert_transition_t t;
    no_change(state, &t);
    if (now_ms < state->last_ms) {
        return t;
    }
    state->last_ms = now_ms;
    deadlines(state, now_ms, &t);
    return t;
}

/* time to the next multiple of period after offset, capped by tick */
static uint64_t due(uint64_t now_ms, uint64_t next_edge_ms, uint32_t tick_ms)
{
    const uint64_t cap = now_ms + tick_ms;
    return next_edge_ms > now_ms && next_edge_ms < cap ? next_edge_ms : cap;
}

alert_pattern_t alert_pattern(const alert_state_t *state, uint64_t now_ms)
{
    alert_pattern_t p = {false, true, now_ms + state->config.tick_ms};
    const uint64_t since = now_ms >= state->entered_ms ? now_ms - state->entered_ms : 0U;
    uint64_t edge = now_ms + state->config.tick_ms;
    switch (state->phase) {
    case ALERT_PHASE_SUSPECT: {
        const uint64_t ph = since % SUSPECT_PERIOD_MS;
        const bool on = ph < SUSPECT_ON_MS;
        p.buzzer_on = on && !state->muted_episode;
        p.led_on = on;
        edge = now_ms + (on ? SUSPECT_ON_MS - ph : SUSPECT_PERIOD_MS - ph);
        break;
    }
    case ALERT_PHASE_ALARM: {
        bool on;
        if (since < ALARM_ESCALATE_MS) {
            const uint64_t ph = since % (2U * ALARM_HALF_MS);
            on = ph < ALARM_HALF_MS;
            edge = now_ms + (on ? ALARM_HALF_MS - ph : 2U * ALARM_HALF_MS - ph);
        } else {
            /* a driver who did not open the eyes in 3 s gets a harder, almost continuous sound */
            const uint64_t ph = (since - ALARM_ESCALATE_MS) % ALARM_HARD_PERIOD_MS;
            on = ph < ALARM_HARD_ON_MS;
            edge = now_ms + (on ? ALARM_HARD_ON_MS - ph : ALARM_HARD_PERIOD_MS - ph);
        }
        p.buzzer_on = on && !state->muted_episode && !state->alarm_timed_out;
        p.led_on = on;
        break;
    }
    case ALERT_PHASE_CAMERA_FAULT: {
        /* three pulses at the start of every fault_repeat_ms period, buzzer and LED together */
        const uint64_t ph = since % state->config.fault_repeat_ms;
        const uint64_t slot = ph / FAULT_PULSE_MS;
        const bool on = slot < 2U * FAULT_PULSES && (slot % 2U) == 0U;
        p.buzzer_on = on && !state->muted_episode;
        p.led_on = on;
        edge = slot < 2U * FAULT_PULSES ? now_ms + (FAULT_PULSE_MS - ph % FAULT_PULSE_MS)
                                        : now_ms + (state->config.fault_repeat_ms - ph);
        break;
    }
    case ALERT_PHASE_NO_FACE: {
        /* quiet, LED slow single flash */
        const uint64_t ph = since % NO_FACE_PERIOD_MS;
        const bool on = ph < NO_FACE_ON_MS;
        p.buzzer_on = false;
        p.led_on = on;
        edge = now_ms + (on ? NO_FACE_ON_MS - ph : NO_FACE_PERIOD_MS - ph);
        break;
    }
    case ALERT_PHASE_FACE_LOST_ALARM: {
        const uint64_t ph = since % (2U * FACE_LOST_HALF_MS);
        const bool on = ph < FACE_LOST_HALF_MS;
        p.buzzer_on = on && !state->muted_episode && !state->alarm_timed_out;
        p.led_on = on;
        edge = now_ms + (on ? FACE_LOST_HALF_MS - ph : 2U * FACE_LOST_HALF_MS - ph);
        break;
    }
    default: /* AWAKE: LED steady on, quiet */
        p.buzzer_on = false;
        p.led_on = true;
        break;
    }
    p.next_due_ms = due(now_ms, edge, state->config.tick_ms);
    return p;
}

/* ---- D-019 calibration cues: n beeps of on_ms with off_ms between them ---- */
static bool cue_shape(alert_cue_t cue, uint32_t *n, uint32_t *on_ms, uint32_t *off_ms)
{
    switch (cue) {
    case ALERT_CUE_OPEN: *n = 1U; *on_ms = 600U; *off_ms = 0U; return true;
    case ALERT_CUE_CLOSE: *n = 2U; *on_ms = 150U; *off_ms = 150U; return true;
    case ALERT_CUE_DONE: *n = 3U; *on_ms = 150U; *off_ms = 150U; return true;
    case ALERT_CUE_FAIL: *n = 2U; *on_ms = 400U; *off_ms = 200U; return true;
    case ALERT_CUE_REST1: *n = 5U; *on_ms = 100U; *off_ms = 100U; return true;
    case ALERT_CUE_REST2: *n = 4U; *on_ms = 500U; *off_ms = 250U; return true;
    default: return false;
    }
}

bool alert_cue_level(alert_cue_t cue, uint64_t since_ms, bool *on, uint32_t *next_edge_in_ms)
{
    uint32_t n = 0U, on_ms = 0U, off_ms = 0U;
    *on = false;
    *next_edge_in_ms = 0U;
    if (!cue_shape(cue, &n, &on_ms, &off_ms)) {
        return false;
    }
    const uint64_t period = (uint64_t)on_ms + off_ms;
    const uint64_t total = period * n - off_ms; /* no gap after the last beep */
    if (since_ms >= total) {
        return false;
    }
    const uint64_t ph = since_ms % period;
    *on = ph < on_ms;
    *next_edge_in_ms = (uint32_t)(*on ? on_ms - ph : period - ph);
    return true;
}

const char *alert_cue_name(alert_cue_t cue)
{
    switch (cue) {
    case ALERT_CUE_NONE: return "NONE";
    case ALERT_CUE_OPEN: return "OPEN";
    case ALERT_CUE_CLOSE: return "CLOSE";
    case ALERT_CUE_DONE: return "DONE";
    case ALERT_CUE_FAIL: return "FAIL";
    case ALERT_CUE_REST1: return "REST1";
    case ALERT_CUE_REST2: return "REST2";
    default: return "UNKNOWN";
    }
}

const char *alert_phase_name(alert_phase_t phase)
{
    switch (phase) {
    case ALERT_PHASE_AWAKE: return "AWAKE";
    case ALERT_PHASE_SUSPECT: return "SUSPECT";
    case ALERT_PHASE_ALARM: return "ALARM";
    case ALERT_PHASE_CAMERA_FAULT: return "CAMERA_FAULT";
    case ALERT_PHASE_NO_FACE: return "NO_FACE";
    case ALERT_PHASE_FACE_LOST_ALARM: return "FACE_LOST_ALARM";
    default: return "UNKNOWN";
    }
}

const char *alert_obs_name(alert_obs_kind_t kind)
{
    switch (kind) {
    case ALERT_OBS_OPEN: return "OPEN";
    case ALERT_OBS_CLOSED: return "CLOSED";
    case ALERT_OBS_NO_FACE: return "NO_FACE";
    case ALERT_OBS_CAMERA_FAULT: return "CAMERA_FAULT";
    case ALERT_OBS_CAMERA_RECOVERED: return "CAMERA_RECOVERED";
    case ALERT_OBS_ACK: return "ACK";
    default: return "UNKNOWN";
    }
}

const char *alert_source_name(alert_source_t source)
{
    switch (source) {
    case ALERT_SRC_MOCK_SERIAL: return "MOCK_SERIAL";
    case ALERT_SRC_CAMERA: return "CAMERA";
    case ALERT_SRC_BUTTON: return "BUTTON";
    default: return "UNKNOWN";
    }
}

const char *alert_result_name(alert_result_t result)
{
    switch (result) {
    case ALERT_ACCEPTED: return "accepted";
    case ALERT_REJECTED_TIME: return "time_backwards";
    case ALERT_REJECTED_INVALID: return "invalid";
    case ALERT_REJECTED_SOURCE: return "mock_cannot_clear_camera_fault";
    case ALERT_REJECTED_STATE: return "no_camera_fault";
    default: return "unknown";
    }
}
