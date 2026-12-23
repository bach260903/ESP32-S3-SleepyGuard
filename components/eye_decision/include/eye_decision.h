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
    /* D-035: closed eyes read near the top. Readings between closed_thr and sure_thr may as well be half-open eyes
     * behind glasses, in bad light or lowered to a screen: such a closure is in doubt */
    float sure_thr;            /* mean reading at or above this: sure, it counts at once; set together with closed_thr */
    uint32_t sure_mean_ms;     /* the mean goes over this much of the closure, all of it when it is younger (1000) */
    uint32_t doubt_hold_ms;    /* in doubt for this long: it counts too (2500); 0 = no doubts */
    uint32_t doubt_until_ms;   /* a closure younger than this may go back into doubt: the alarm time (1500), an alarm that
                                * sounds is never taken back */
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
    bool looks_closed;        /* from the first closed reading to the next open one, whether reported or held back */
    uint64_t looks_since_ms;  /* since when: D-020 and D-035 hold a closure back for some time from here on */
    float looks_mean;         /* D-035: mean reading of it */
    uint32_t looks_mean_ms;   /* D-035: over this much time */
    bool holding;             /* D-020: it was seen in the away posture and is held back; only an open reading ends that */
    uint32_t cancels;         /* closures taken back: the body moved away (D-020) or the eyes are not surely closed (D-035) */
    uint32_t away_hold_expiries; /* D-020: holds that ran out and became closures */
    uint64_t eyes_ms;         /* the last readable frame */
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
/* D-019, D-028, D-035: the levels of this driver. The eye state starts afresh, so the next readable frame sends OPEN or
 * CLOSED; face and garbled-frame tracking are kept. Returns false (nothing changed) when they would make the config
 * invalid. */
bool eye_decision_set_levels(eye_decision_t *d, float closed_thr, float hyst, float sure_thr);
/* D-034: the same while the watch goes on: nothing starts afresh, a running closure goes on. */
bool eye_decision_adjust(eye_decision_t *d, float closed_thr, float hyst, float sure_thr);
/* p(closed) below this is open. */
float eye_decision_open_below(const eye_decision_t *d);
/* How long the running closure has lasted; 0 without one. */
uint32_t eye_decision_closed_ms(const eye_decision_t *d, uint64_t at_ms);
/* How long the eyes have looked closed, reported or held back; 0 when they do not. */
uint32_t eye_decision_looks_closed_ms(const eye_decision_t *d, uint64_t at_ms);
const char *eye_out_name(eye_out_t out);

#ifdef __cplusplus
}
#endif

#endif
