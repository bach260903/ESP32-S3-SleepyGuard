#ifndef POSTURE_GATE_H
#define POSTURE_GATE_H

/* Feature 004, D-020: compares the face posture of a frame with the posture measured during the
 * calibration (eyes open, driving position). With a seatbelt the body stays put: a dozing head tips
 * forward or sideways (NOD), while looking down at a phone or leaning moves the whole face (AWAY).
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
} posture_t;

typedef struct {
    float max_dy;          /* |cy - base cy| / base d above this: moved (0.40) */
    float max_dx;          /* |cx - base cx| / base d above this: moved (0.60) */
    float min_scale;       /* d / base d below this: moved back (0.75) */
    float max_scale;       /* d / base d above this: moved forward (1.30) */
    float tip_pitch_ratio; /* pitch / base pitch below this: head tipping forward, a nod (0.85) */
    float tilt_roll_deg;   /* |roll - base roll| above this: head tilting sideways, a nod (20) */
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

#ifdef __cplusplus
}
#endif

#endif
