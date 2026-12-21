#ifndef ALERT_LOGIC_H
#define ALERT_LOGIC_H

/* Feature 002: driver alert state machine. Pure C, no ESP-IDF: timestamps are monotonic milliseconds
 * supplied by the caller, so every boundary can be tested on the PC (D-008). See
 * specs/002-buzzer-state-controller/data-model.md. */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t suspect_ms;      /* continuous closure before SUSPECT (default 750) */
    uint32_t alarm_ms;        /* continuous closure before ALARM (default 1500, D-005) */
    uint32_t fault_repeat_ms; /* camera fault pattern and status log period (5000) */
    uint32_t tick_ms;         /* longest gap between output updates (at most 50) */
    uint32_t alarm_max_ms;    /* longest ALARM sound per closure; then the buzzer stops by itself and
                               * the LED keeps flashing (0 = no limit) */
    uint32_t face_lost_alarm_ms; /* D-018: face lost during SUSPECT/ALARM for this long -> own pattern,
                                  * also capped at alarm_max_ms (0 = off) */
} alert_config_t;

typedef enum {
    ALERT_OBS_OPEN = 0,
    ALERT_OBS_CLOSED,
    ALERT_OBS_NO_FACE,
    ALERT_OBS_CAMERA_FAULT,
    ALERT_OBS_CAMERA_RECOVERED,
    ALERT_OBS_ACK,
} alert_obs_kind_t;

typedef enum {
    ALERT_SRC_MOCK_SERIAL = 0,
    ALERT_SRC_CAMERA,
    ALERT_SRC_BUTTON,
} alert_source_t;

typedef struct {
    alert_obs_kind_t kind;
    uint64_t at_ms;
    alert_source_t source;
    const char *fault_code; /* CAMERA_FAULT only: nonempty code, for example FRAME_TIMEOUT */
    const char *cause;      /* CAMERA_FAULT only: latest diagnostic cause */
} alert_observation_t;

typedef enum {
    ALERT_PHASE_AWAKE = 0,
    ALERT_PHASE_SUSPECT,
    ALERT_PHASE_ALARM,
    ALERT_PHASE_CAMERA_FAULT,
    ALERT_PHASE_NO_FACE,
    ALERT_PHASE_FACE_LOST_ALARM, /* D-018: face lost after a closure alert; D-023: 2 long beeps at 0 s and 15 s, then LED only */
} alert_phase_t;

typedef struct {
    alert_config_t config;
    alert_phase_t phase;
    bool closed;              /* an uninterrupted CLOSED episode is running */
    uint64_t closed_since_ms; /* valid while closed */
    bool muted_episode;       /* ACK latch for the current closure or fault episode */
    bool alarm_timed_out;     /* ALARM or FACE_LOST_ALARM sounded alarm_max_ms and stopped by itself */
    bool lost_during_alert;   /* D-018: the current NO_FACE started during SUSPECT or ALARM */
    uint64_t entered_ms;      /* entry time of the current phase (pattern origin) */
    uint64_t last_ms;         /* last accepted observation or tick time */
    const char *fault_code;   /* while CAMERA_FAULT */
    const char *last_cause;   /* while CAMERA_FAULT */
    alert_source_t fault_source;
} alert_state_t;

typedef enum {
    ALERT_ACCEPTED = 0,
    ALERT_REJECTED_TIME,    /* timestamp earlier than the last accepted one */
    ALERT_REJECTED_INVALID, /* unknown kind/source or missing fault code */
    ALERT_REJECTED_SOURCE,  /* a mock RECOVERED cannot clear a real camera fault */
    ALERT_REJECTED_STATE,   /* RECOVERED while no camera fault is active */
} alert_result_t;

typedef struct {
    bool changed;
    alert_phase_t from;
    alert_phase_t to;
    const char *reason; /* stable code for the ALERT_STATE log line */
} alert_transition_t;

typedef struct {
    bool buzzer_on;       /* logical, before polarity mapping */
    bool led_on;          /* logical, before polarity mapping */
    uint64_t next_due_ms; /* next output edge, never more than tick_ms ahead */
} alert_pattern_t;

/* Feature 004, D-019: one-off calibration cues, played by the alert task while AWAKE or NO_FACE
 * (feature 005 adds the D-021 break advice cues, played the same way, never over an alarm).
 * D-023 sound rule: in calibration the number of beeps is the step; advice is short beeps in repeated
 * groups; only closed eyes (SUSPECT, ALARM) sound without a stop. */
typedef enum {
    ALERT_CUE_NONE = 0,
    ALERT_CUE_OPEN,  /* step 1, 1 beep (300 ms): open the eyes */
    ALERT_CUE_CLOSE, /* step 2, 2 beeps (200 ms): close the eyes */
    ALERT_CUE_DONE,  /* step 3, 3 beeps (200 ms): calibrated */
    ALERT_CUE_FAIL,  /* 1 long beep (1 s): this attempt failed, start again */
    ALERT_CUE_REST1, /* D-021/D-023 level 1: 2 groups of "beep-beep": signs of drowsiness, take a break */
    ALERT_CUE_REST2, /* D-021/D-023 level 2: 3 groups of 4 quick beeps: not fit to drive, pull over */
} alert_cue_t;

/* Level of a cue since_ms after it started (buzzer and LED together). Returns false once the cue is
 * over (and for unknown cues); *next_edge_in_ms is the time to the next level change. */
bool alert_cue_level(alert_cue_t cue, uint64_t since_ms, bool *on, uint32_t *next_edge_in_ms);
const char *alert_cue_name(alert_cue_t cue);

bool alert_config_valid(const alert_config_t *config);
void alert_init(alert_state_t *state, const alert_config_t *config, uint64_t now_ms);

/* Applies one observation at its own timestamp, then any deadline reached at that time. The event
 * wins over a deadline at the same instant (an OPEN at exactly suspect_ms prevents SUSPECT). */
alert_result_t alert_observe(alert_state_t *state, const alert_observation_t *obs, alert_transition_t *transition);

/* Advances deadlines to now_ms. A clock that goes backwards changes nothing. */
alert_transition_t alert_tick(alert_state_t *state, uint64_t now_ms);

/* Output levels for now_ms, derived only from the state (no sleeping). */
alert_pattern_t alert_pattern(const alert_state_t *state, uint64_t now_ms);

const char *alert_phase_name(alert_phase_t phase);
const char *alert_obs_name(alert_obs_kind_t kind);
const char *alert_source_name(alert_source_t source);
const char *alert_result_name(alert_result_t result);

#ifdef __cplusplus
}
#endif

#endif
