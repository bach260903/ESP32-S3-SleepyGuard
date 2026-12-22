#ifndef DROWSY_MONITOR_H
#define DROWSY_MONITOR_H

/* Feature 005, D-021: drowsiness over minutes, from eye statistics (pure C, host tested). The eye
 * decision already alarms on one long closure (a microsleep). This module looks at the trend that comes
 * before: PERCLOS (share of eye-closed time) against the driver's own start-of-trip level, long blinks,
 * microsleeps already alarmed, and driving time. It gives a level (0 none, 1 signs of drowsiness, 2 not
 * fit to drive) and says when to play a "take a break" cue. Timestamps are monotonic milliseconds. */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define DROWSY_MAX_WINDOW_S 300U
#define DROWSY_MAX_LONG 32U
#define DROWSY_MAX_MICRO 16U

typedef struct {
    uint32_t perclos_window_s;  /* PERCLOS window, seconds (180) */
    float min_coverage;         /* share of window seconds that need a usable frame (0.5) */
    float perclos_l1;           /* level 1 at or above max(this, baseline + l1_delta) (0.12) */
    float perclos_l1_delta;     /* (0.06) */
    float perclos_l2;           /* level 2 at or above max(this, baseline + l2_delta) (0.20) */
    float perclos_l2_delta;     /* (0.12) */
    float perclos_max_base;     /* start-of-trip PERCLOS above this: PERCLOS rules off (0.25) */
    uint32_t long_closure_ms;   /* a closure this long but shorter than microsleep_ms is a long blink (500) */
    uint32_t long_window_ms;    /* (300000) */
    uint32_t long_l1_count;     /* long blinks in the window for level 1 (3) */
    uint32_t microsleep_ms;     /* a closure this long is a microsleep, already alarmed (1500) */
    uint32_t micro_window_ms;   /* (900000) */
    uint32_t micro_l2_count;    /* microsleeps in the window for level 2; one gives level 1 (2) */
    uint32_t drive_break_ms;    /* driving this long without a rest: level 1 (7200000) */
    uint32_t rest_ms;           /* no face this long counts as a rest: everything starts again (900000) */
    uint32_t l1_repeat_ms;      /* cue again while level 1 lasts (300000) */
    uint32_t l2_repeat_ms;      /* cue again while level 2 lasts (120000) */
    uint32_t yawn_window_ms;    /* feature 006: yawns counted in this window (900000) */
    uint32_t yawn_l1_count;     /* yawns in the window for level 1 (3) */
} drowsy_config_t;

typedef enum {
    DROWSY_CUE_NONE = 0,
    DROWSY_CUE_L1, /* signs of drowsiness: consider a break */
    DROWSY_CUE_L2, /* not fit to drive: pull over and rest */
    DROWSY_CUE_BREAK, /* level 1 from driving time only: take a break */
    DROWSY_CUE_YAWN,  /* level 1 from yawning (and maybe driving time) only: stop and rest */
} drowsy_cue_t;

/* reasons, as bits */
#define DROWSY_R_PERCLOS1 0x01U
#define DROWSY_R_PERCLOS2 0x02U
#define DROWSY_R_LONG 0x04U
#define DROWSY_R_MICRO1 0x08U
#define DROWSY_R_MICRO2 0x10U
#define DROWSY_R_DRIVE 0x20U
#define DROWSY_R_LATCH 0x40U /* level 2 happened since the last rest: at least level 1 */
#define DROWSY_R_YAWN 0x80U  /* feature 006: frequent yawning */
#define DROWSY_MAX_YAWN 16U

typedef struct {
    uint16_t valid;  /* usable frames in this second */
    uint16_t closed; /* of them, eyes closed */
} drowsy_bucket_t;

typedef struct {
    drowsy_config_t config;
    bool started;
    uint64_t start_ms;      /* monitoring or last rest */
    uint64_t perclos_ms;    /* PERCLOS counted since here: start_ms, or the last recalibration (D-026) */
    uint64_t last_face_ms;  /* last frame with a face */
    uint64_t last_sec;      /* second of the newest bucket */
    drowsy_bucket_t buckets[DROWSY_MAX_WINDOW_S];
    bool base_valid;
    float base_perclos;     /* PERCLOS of the first full window: the driver's own level */
    bool perclos_off;       /* base too high: PERCLOS unreliable for this driver/light */
    uint64_t long_end_ms[DROWSY_MAX_LONG];
    uint32_t n_long;        /* entries used (ring, newest at (head-1)) */
    uint32_t long_head;
    uint64_t micro_end_ms[DROWSY_MAX_MICRO];
    uint32_t n_micro;
    uint32_t micro_head;
    bool latched_l2;
    int level;              /* level reported by the last drowsy_update */
    uint64_t last_cue_ms;
    int last_cue_level;     /* level of the last cue (0: none since the rest) */
    uint32_t rests;
    bool closure_open;      /* drowsy_eye_closed seen, waiting for drowsy_eye_opened */
    bool closure_counts;
    uint64_t closure_start_ms;
    uint64_t yawn_ms[DROWSY_MAX_YAWN];
    uint32_t n_yawn;
    uint32_t yawn_head;
} drowsy_monitor_t;

typedef struct {
    int level;
    uint32_t reasons;
    drowsy_cue_t cue;    /* play now, or NONE */
    float perclos;       /* -1 when the window is not usable yet */
    float coverage;
    uint32_t long_count;
    uint32_t micro_count;
    uint32_t yawn_count;
    uint64_t drive_ms;
} drowsy_advice_t;

bool drowsy_config_valid(const drowsy_config_t *config);
void drowsy_init(drowsy_monitor_t *m, const drowsy_config_t *config, uint64_t now_ms);

/* D-026: the eye threshold was calibrated again during a trip. Driving time, yawns, long blinks,
 * microsleeps and a level 2 that happened stay: pressing the button is not a rest. Only PERCLOS starts
 * again, because "closed" means something else under the new threshold. */
void drowsy_recalibrated(drowsy_monitor_t *m, uint64_t now_ms);

/* One analysed frame. usable: face found, eyes readable, frame not garbled and the body in the driving
 * posture (frames away from it, e.g. looking at a phone, say nothing about the eyelids). closed: the
 * eye decision's state is CLOSED. Frames must come in time order. */
void drowsy_frame(drowsy_monitor_t *m, uint64_t at_ms, bool face, bool usable, bool closed);

/* A finished closure of the eye decision (CLOSED at start_ms, then OPEN or no face at end_ms). */
void drowsy_closure(drowsy_monitor_t *m, uint64_t start_ms, uint64_t end_ms);

/* The same from the eye decision's outputs: CLOSED starts a closure (counts = false for one that came
 * from looking down too long, D-020), OPEN / NO_FACE / a camera fault ends it (discard = true when the
 * OPEN only cancelled a closure because the body moved away). */
void drowsy_eye_closed(drowsy_monitor_t *m, uint64_t at_ms, bool counts);
void drowsy_eye_opened(drowsy_monitor_t *m, uint64_t at_ms, bool discard);

/* The closure now running turned out to be a look down that lasted the whole posture hold (D-020): it will
 * not be counted when it ends. */
void drowsy_eye_uncount(drowsy_monitor_t *m);

/* Feature 006: one yawn, counted at its end. */
void drowsy_yawn(drowsy_monitor_t *m, uint64_t at_ms);

/* Level and cue at now_ms. Call it regularly (each frame is fine); a cue is returned once per rise or
 * repeat period. can_cue: the speaker is free for advice now (no closure or alarm running); a due cue
 * waits for the next call where it is, it is not used up. The baseline is only taken from a window that
 * ends within the first 15 minutes; without one the absolute PERCLOS thresholds apply. */
drowsy_advice_t drowsy_update(drowsy_monitor_t *m, uint64_t now_ms, bool can_cue);

const char *drowsy_cue_name(drowsy_cue_t cue);

#ifdef __cplusplus
}
#endif

#endif
