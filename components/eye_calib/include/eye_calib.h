#ifndef EYE_CALIB_H
#define EYE_CALIB_H

/* Feature 004, D-019: per-driver eye threshold from a two-state calibration at start-up.
 * Face steady -> cue OPEN (1 long beep, eyes open 5 s) -> cue CLOSE (2 beeps, eyes closed) -> cue DONE
 * (3 beeps) -> monitoring after a short grace. threshold = (median_open + median_closed) / 2, clamped.
 * A failed attempt (too few frames, open eyes read as closed, too little separation) plays cue FAIL and
 * starts again. After max_attempts (D-025) the threshold comes from the open eyes alone: the 90 % point of
 * the attempt with the lowest open median plus fallback_margin; without any usable open phase the default. Pure C, monotonic milliseconds from the caller, frame
 * driven (call it for every analysed frame), host tested. */

#include <stdbool.h>
#include <stdint.h>

#include "posture_gate.h"

#ifdef __cplusplus
extern "C" {
#endif

#define EYE_CALIB_MAX_OPEN 160U
#define EYE_CALIB_MAX_CLOSED 80U

typedef struct {
    uint32_t face_steady_ms;    /* eyes readable this long before the OPEN cue (1000) */
    uint32_t open_ms;           /* OPEN phase, from its cue (5000) */
    uint32_t open_settle_ms;    /* frames this soon after the OPEN cue are ignored (1000) */
    uint32_t closed_ms;         /* CLOSED phase, from its cue (2500) */
    uint32_t closed_settle_ms;  /* frames this soon after the CLOSE cue are ignored (900) */
    uint32_t min_open_frames;   /* (20) */
    uint32_t min_closed_frames; /* (8) */
    float min_separation;       /* median_closed - median_open needed (0.15) */
    float thr_min;              /* (0.20) */
    float thr_max;              /* (0.80) */
    float default_thr;          /* used after max_attempts failures (0.80) */
    uint32_t max_attempts;      /* (3) */
    uint32_t retry_pause_ms;    /* after a FAIL cue, before waiting for a steady face again (2000) */
    uint32_t grace_ms;          /* after the DONE (or final FAIL) cue, before monitoring (1000) */
    float max_open;             /* D-025: open median above this: the attempt fails, open_high (0.35) */
    float fallback_margin;      /* D-025: threshold after giving up = open 90 % point + this; 0 = default_thr (0.15) */
    float fallback_min;         /* D-025: that threshold is at least this, at most default_thr (0.25) */
} eye_calib_config_t;

typedef enum {
    CALIB_WAIT_FACE = 0,
    CALIB_OPEN,
    CALIB_CLOSED,
    CALIB_PAUSE,
    CALIB_GRACE,
    CALIB_DONE,
} eye_calib_phase_t;

typedef enum {
    CALIB_EV_NONE = 0,
    CALIB_EV_CUE_OPEN,  /* play 1 long beep: open the eyes */
    CALIB_EV_CUE_CLOSE, /* play 2 beeps: close the eyes */
    CALIB_EV_CUE_DONE,  /* play 3 beeps: calibrated */
    CALIB_EV_CUE_FAIL,  /* play the fail cue: this attempt failed, another follows */
    CALIB_EV_DEFAULT,   /* play the fail cue: gave up, default threshold */
    CALIB_EV_MONITOR,   /* grace over: start monitoring with eye_calib_t.threshold */
} eye_calib_event_t;

typedef struct {
    eye_calib_config_t config;
    eye_calib_phase_t phase;
    uint64_t phase_ms;      /* start of the current phase (time of its cue) */
    uint64_t last_ms;
    bool steady;            /* WAIT_FACE: eyes readable since steady_since_ms */
    uint64_t steady_since_ms;
    uint32_t attempt;       /* attempts finished (failed or done) */
    float open_p[EYE_CALIB_MAX_OPEN];
    uint32_t n_open;
    float closed_p[EYE_CALIB_MAX_CLOSED];
    uint32_t n_closed;
    float median_open;      /* of the last finished attempt */
    float median_closed;
    posture_t pose[EYE_CALIB_MAX_OPEN]; /* D-020: posture samples of the OPEN phase (after the settle time) */
    uint32_t n_pose;
    posture_baseline_t posture; /* of the last finished attempt with enough samples (D-020) */
    float threshold;        /* valid from CALIB_EV_CUE_DONE / CALIB_EV_DEFAULT on */
    bool used_default;       /* gave up: threshold not from both states */
    bool used_fallback;      /* D-025: gave up, but the threshold comes from the open eyes (used_default too) */
    bool have_open;          /* D-025: an attempt had enough open frames */
    float best_open_median;  /* the lowest open median of the attempts so far */
    float best_open_p90;     /* 90 % point of the open frames of that attempt */
    const char *fail_reason; /* of the last failed attempt: open_frames, closed_frames, open_high, separation */
} eye_calib_t;

bool eye_calib_config_valid(const eye_calib_config_t *config);
void eye_calib_init(eye_calib_t *c, const eye_calib_config_t *config, uint64_t now_ms);
/* Start again from WAIT_FACE with a fresh attempt budget (bench command CALIBRATE). */
void eye_calib_restart(eye_calib_t *c, uint64_t now_ms);
/* D-020: the posture of a frame with a face; call it before eye_calib_frame for the same frame. Samples
 * of the OPEN phase after its settle time make the posture baseline when the attempt finishes. */
void eye_calib_posture(eye_calib_t *c, const posture_t *pose, uint64_t at_ms);
/* One analysed frame: eye_ok and p (mean p(closed)) as from face_eye. Returns at most one event. */
eye_calib_event_t eye_calib_frame(eye_calib_t *c, bool eye_ok, float p, uint64_t at_ms);
bool eye_calib_done(const eye_calib_t *c);
const char *eye_calib_event_name(eye_calib_event_t ev);
const char *eye_calib_phase_name(eye_calib_phase_t phase);

#ifdef __cplusplus
}
#endif

#endif
