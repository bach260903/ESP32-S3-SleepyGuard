#ifndef EYE_AUTO_H
#define EYE_AUTO_H

/* Feature 011, D-034: the watch starts by itself, nobody has to follow any beeps, and the threshold follows the driver.
 *
 * Start: the driver sits still for steady_ms with eyes that read open: that is the first driving posture, the watch
 * begins. Somebody who does not sit still, looks down or sleeps from the start is watched all the same after wait_ms,
 * without a posture until one is found.
 *
 * Threshold: `at` of the way from the open to the closed eyes. How the open eyes of this driver read, in this light and
 * with these glasses, is where most of the time is: the `quantile` of the readings of about the last minute (tau_ms).
 * Blinks, a look down at the speedometer and even a very sleepy driver do not move it; readings of a closure that is
 * going on count for less, so a sleeping driver does not become "open" before his alarm has ended by itself. Closed eyes
 * read about closed_level with every light measured so far; a guided calibration (eye_calib) measures it.
 *
 * Pure C, monotonic milliseconds from the caller, frame driven, host tested. */

#include <stdbool.h>
#include <stdint.h>

#include "posture_gate.h"

#ifdef __cplusplus
extern "C" {
#endif

#define EYE_AUTO_BINS 50U

typedef struct {
    uint32_t steady_ms;  /* a posture kept this long with open eyes starts the watch (3000) */
    uint32_t gap_ms;     /* not readable for longer than this: the time starts again (400) */
    uint32_t wait_ms;    /* readable eyes for this long without it: watch without a posture (15000) */
    float same;          /* kept: the eyes stay within this many eye distances of their mean place (0.35) */
    float start_max;     /* open: they read below this in the mean (0.60) */
    uint32_t tau_ms;     /* readings are forgotten with this time constant (60000) */
    float quantile;      /* (0.40) */
    float closed_weight; /* weight of a reading during a closure (0.25) */
    float closed_level;  /* (0.92) */
    float at;            /* (0.60) */
    float sure_at;       /* D-035: from this far on the way from the threshold to the closed eyes nobody doubts a closure (0.60) */
    float thr_min;       /* (0.20) */
    float thr_max;       /* (0.80) */
    float max_hyst;      /* back to OPEN below threshold - hyst: half the way to the open eyes, at most this (0.10) */
} eye_auto_config_t;

typedef enum {
    EYE_AUTO_NONE = 0,
    EYE_AUTO_START,   /* begin the watch, with `posture` (which may be invalid) */
    EYE_AUTO_POSTURE, /* the watch began without a posture: here is one */
} eye_auto_event_t;

typedef struct {
    eye_auto_config_t config;
    bool started;
    bool present;            /* readable eyes seen, first at first_ms, last at seen_ms */
    uint64_t first_ms, seen_ms;
    bool run;                /* a posture is being kept since run_ms */
    uint64_t run_ms;
    uint32_t n;
    float p_sum;
    posture_t mean;
    posture_baseline_t posture;
    float w[EYE_AUTO_BINS];  /* weight of the readings, by value */
    float total;
    bool any;
    uint64_t last_ms;
    float level;             /* how the open eyes read */
    float thr, hyst;
    float sure;              /* D-035 */
} eye_auto_t;

bool eye_auto_config_valid(const eye_auto_config_t *config);
void eye_auto_init(eye_auto_t *a, const eye_auto_config_t *config, uint64_t now_ms);
/* One frame with readable eyes of the driver: his posture, p(closed), and whether a closure is going on. Then a->thr and
 * a->hyst are the levels for the eye decision. */
eye_auto_event_t eye_auto_frame(eye_auto_t *a, const posture_t *pose, float p, bool closure, uint64_t at_ms);
/* A guided calibration has measured both states: they count from here on, and the start is over. have_posture: it has
 * found the driving posture too; else the next one kept is reported. */
void eye_auto_measured(eye_auto_t *a, float open, float closed, bool have_posture, uint64_t at_ms);

#ifdef __cplusplus
}
#endif

#endif
