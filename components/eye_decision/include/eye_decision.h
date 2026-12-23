#ifndef EYE_DECISION_H
#define EYE_DECISION_H

/* Feature 004: turns per-frame face/eye analysis into alert observations (OPEN, CLOSED, NO_FACE, garbled
 * camera fault and its recovery). Pure C, monotonic milliseconds from the caller, host tested.
 * See specs/004-face-eye-integration/data-model.md. */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float closed_thr;          /* p(closed) at or above this -> CLOSED (0.80) */
    float hyst;                /* back to OPEN below closed_thr - hyst (0.10); when it is small (open and closed eyes
                                * read alike) one open reading may be noise: two in a row end a closure (D-028) */
    uint32_t face_lost_ms;     /* face missing this long -> NO_FACE (2000) */
    uint32_t broken_run_fault; /* consecutive garbled frames -> camera fault FRAME_GARBLED (5) */
    uint32_t broken_clear_ms;  /* clean frames this long after a garbled fault -> recovered (1000) */
    uint32_t away_cancel_ms;   /* D-020: a closure younger than this is cancelled when the body moves
                                * away from the driving posture (700, below the 750 ms SUSPECT, so a
                                * cancelled closure never sounds); 0 = posture gate off */
    uint32_t away_hold_ms;     /* D-020: eyes that look closed in the away posture are held back at most
                                * this long, then they count as a closure (5000): looking down can delay
                                * an alarm, never suppress it. Must be above away_cancel_ms when the gate is on */
} eye_decision_config_t;

typedef struct {
    bool broken;    /* frame failed the garbled-frame check */
    bool face;      /* a face with eye keypoints was found */
    bool eye_ok;    /* both eyes readable */
    float p_closed; /* mean p(closed) of both eyes, valid when eye_ok */
    bool away;      /* D-020: posture AWAY from the calibrated driving posture (looking down at a phone) */
} eye_frame_t;

typedef enum {
    EYE_OUT_NONE = 0,
    EYE_OUT_OPEN,
    EYE_OUT_CLOSED,
    EYE_OUT_NO_FACE,
    EYE_OUT_FAULT_GARBLED,
    EYE_OUT_RECOVERED,
} eye_out_t;

typedef enum { EYE_STATE_UNKNOWN = 0, EYE_STATE_OPEN, EYE_STATE_CLOSED } eye_state_t;

typedef struct {
    eye_decision_config_t config;
    eye_state_t eye;      /* last state sent */
    uint64_t closed_since_ms; /* frame time of the last CLOSED sent */
    bool closed_no_cancel;    /* D-020: this closure came from a hold that ran out: never cancelled */
    bool holding;             /* D-020: the eyes look closed in the away posture and are held back */
    uint64_t hold_since_ms;   /* D-020: since when (valid while holding); only an open reading ends it */
    uint32_t away_cancels;    /* closures cancelled by D-020 */
    uint32_t away_hold_expiries; /* holds that ran out and became closures */
    uint64_t last_ms;
    uint64_t face_seen_ms;
    bool no_face_sent;
    uint32_t open_run;        /* D-028: open readings in a row */
    uint32_t broken_run;
    bool garbled_fault;
    bool clean_counting;
    uint64_t clean_since_ms;
} eye_decision_t;

bool eye_decision_config_valid(const eye_decision_config_t *config);
void eye_decision_init(eye_decision_t *d, const eye_decision_config_t *config, uint64_t now_ms);
/* One frame at at_ms. Returns the observation to send, or EYE_OUT_NONE (send only on change). */
eye_out_t eye_decision_frame(eye_decision_t *d, const eye_frame_t *frame, uint64_t at_ms);
/* D-019: new closed threshold from the calibration (hysteresis unchanged). The eye state starts afresh
 * so the next readable frame sends OPEN or CLOSED; face and garbled-frame tracking are kept. Returns
 * false (nothing changed) when the threshold would make the config invalid. */
bool eye_decision_set_threshold(eye_decision_t *d, float closed_thr);
/* D-028: the same with the hysteresis that fits this driver's open eyes (eye_calib_t.hyst). */
bool eye_decision_set_levels(eye_decision_t *d, float closed_thr, float hyst);
/* D-034: the levels follow the driver while the watch goes on: nothing starts afresh, a running closure goes on. False
 * (nothing changed) when they would make the config invalid. */
bool eye_decision_adjust(eye_decision_t *d, float closed_thr, float hyst);
/* p(closed) below this is open. */
float eye_decision_open_below(const eye_decision_t *d);
/* How long the running closure has lasted; 0 without one. */
uint32_t eye_decision_closed_ms(const eye_decision_t *d, uint64_t at_ms);
const char *eye_out_name(eye_out_t out);

#ifdef __cplusplus
}
#endif

#endif
