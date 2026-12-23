#ifndef POSTURE_GATE_H
#define POSTURE_GATE_H

/* Feature 004, D-020: compares the face posture of a frame with the posture measured during the
 * calibration (eyes open, driving position). With a seatbelt the body stays put: a dozing head tips
 * forward or sideways (NOD), while looking down at a phone or leaning moves the whole face (AWAY).
 * D-030: a head turned to the side is AWAY too: behind glasses the eyes cannot be read there (open and closed
 * ones gave the same readings), so a look into the mirror must not sound within 1.5 s.
 * Pure C, host tested. Numbers only. */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float d;        /* distance between the eye keypoints, px */
    float cx;       /* eye midpoint, px */
    float cy;
    float pitch;    /* (nose y - eye line y) / d: smaller when the head tips forward */
    float roll_deg; /* angle of the eye line */
    float yaw;      /* (nose x - eye midpoint x) / d: moves away from its usual value when the head turns */
} posture_t;

typedef struct {
    float max_dy;          /* |cy - base cy| / base d above this: moved (0.40) */
    float max_dx;          /* |cx - base cx| / base d above this: moved (0.60) */
    float min_scale;       /* d / base d below this: moved back (0.75) */
    float max_scale;       /* d / base d above this: moved forward (1.30) */
    float tip_pitch_ratio; /* pitch / base pitch below this: head tipping forward, a nod (0.85) */
    float tilt_roll_deg;   /* |roll - base roll| above this: head tilting sideways, a nod (20) */
    float max_yaw;         /* D-030: |yaw - base yaw| above this: the head is turned (mirror, side road) (0.25) */
} posture_gate_config_t;

typedef struct {
    bool valid;
    posture_t base;
} posture_baseline_t;

typedef enum {
    POSTURE_NORMAL = 0,
    POSTURE_AWAY, /* the body left the driving posture (phone, leaning): eyes that look closed are not dozing */
    POSTURE_NOD,  /* the head tips forward or sideways: a dozing sign, never treated as AWAY */
} posture_class_t;

bool posture_gate_config_valid(const posture_gate_config_t *config);
/* Medians of each field over n samples. Returns false (baseline invalid) for n == 0 or a median eye
 * distance that is not positive. */
bool posture_baseline_from(const posture_t *samples, uint32_t n, posture_baseline_t *out);
/* NORMAL without a valid baseline or a sample without an eye distance. NOD wins over AWAY. */
posture_class_t posture_classify(const posture_gate_config_t *config, const posture_baseline_t *baseline,
                                 const posture_t *sample);
const char *posture_class_name(posture_class_t cls);

/* ---------------------------------------------------------------- D-028: postures change during a trip
 * With the calibrated posture alone, a driver who sits 3 cm lower (or a camera that was nudged) is AWAY for the
 * rest of the trip, and every closure is held back for 5 s. So the driving postures of this trip are kept:
 *   - a posture kept for keep_ms with the eyes open at least half of the time joins the calibrated one. Looking at
 *     a phone does not: the lowered eyes read open in 9 to 20 % of the pictures (posture runs of 2026-12-15), those
 *     of a very sleepy driver in 60 % or more;
 *   - a frame is AWAY only when it is away from every known posture. A restless driver never keeps one long enough:
 *     after keep_ms outside all of them, eyes that have read open half of the time lately are judged as usual.
 *     Back in a known posture for gap_ms, that time starts again;
 *   - a face far to the side of all of them, or much smaller, is somebody else (straight down is the driver who
 *     slumps; a head turned far to the side has its eyes close together but is not a small one, D-033). It counts
 *     as no face at all, so a passenger neither starts nor hides anything. Only when a closure was already sounding
 *     as the driver went out of view, it counts as a face whose eyes cannot be read: that alarm goes on. When only
 *     such a face has been seen for far_ms, the camera or the driver has moved for good: it is judged like any
 *     other until a known posture is seen again. */
#define POSTURE_KNOWN_MAX 3U /* the calibrated posture and the last two learned ones */

typedef struct {
    uint32_t keep_ms; /* a posture kept this long is learned; also the time outside all known ones, and the time
                       * over which "lately" is taken (30000) */
    uint32_t gap_ms;  /* leaving it for less than this does not count: mirror, speedometer (3000) */
    float same;       /* kept: eyes within this many eye distances of its mean (0.35) */
    float min_open;   /* this share of the readable frames must read open (0.50) */
    float far_dist;   /* this many eye distances beside every known posture: another face (3.0) */
    uint32_t far_ms;  /* (20000) */
    uint32_t sounding_ms; /* a closure this long is sounding already, ALERT_SUSPECT_MS (750) */
} posture_learn_config_t;

typedef struct {
    posture_baseline_t known[POSTURE_KNOWN_MAX]; /* [0]: calibrated, never replaced */
    uint32_t next;       /* learned slot to fill next (1 or 2) */
    uint32_t learned;    /* postures learned since the calibration (for the log) */
    bool run;            /* a posture is being watched */
    posture_t mean;
    uint64_t run_ms;     /* since */
    uint64_t in_ms;      /* last frame in it */
    uint32_t n, n_open;  /* its readable frames, and those with open eyes */
    bool out;            /* outside every known posture since out_ms (short returns included) */
    uint64_t out_ms;
    float out_open;      /* share of open readings since then, lately */
    uint64_t out_read_ms; /* last readable frame */
    bool back;           /* back in a known one since back_ms */
    uint64_t back_ms;
    bool far_run;        /* only far faces since far_since_ms */
    uint64_t far_since_ms;
    uint32_t near_closed_ms; /* the running closure when the driver's own face was last seen */
    bool far_keep;       /* it was sounding */
} posture_model_t;

typedef struct {
    posture_class_t cls;
    bool face;     /* false: nobody but another person in view, to be treated as no face */
    bool use_eyes; /* false: another person's face, its eyes say nothing about the driver */
    bool learned;  /* this frame completed a new driving posture */
} posture_frame_t;

bool posture_learn_config_valid(const posture_learn_config_t *k);
/* A new calibration. An invalid baseline switches the gate off (every frame NORMAL). */
void posture_model_init(posture_model_t *m, const posture_baseline_t *calibrated);
/* One frame with a face. readable: the eyes were read; open: and they are open; closed_ms: how long the running
 * closure of the eye decision has lasted (0: none). */
posture_frame_t posture_model_frame(posture_model_t *m, const posture_gate_config_t *g, const posture_learn_config_t *k,
                                    const posture_t *p, bool readable, bool open, uint32_t closed_ms, uint64_t at_ms);

#ifdef __cplusplus
}
#endif

#endif
