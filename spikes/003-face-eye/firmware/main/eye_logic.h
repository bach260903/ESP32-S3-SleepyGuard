// Pure eye-state logic: per-person calibration, hysteresis, closed-eye timer,
// PERCLOS and the drowsiness state. No ESP-IDF dependency, tested on the PC.
// ASCII only.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    // raw: patch 0.50 x 0.34 of the eye distance, every pixel
    EYE_FEAT_STD = 0,   // luma std / luma mean inside the eye patch
    EYE_FEAT_VGRAD = 1, // mean |row-to-row luma difference| / luma mean
    EYE_FEAT_DARK = 2,  // fraction of pixels darker than 0.55 * p90 of the patch
    // robust (glasses): narrower patch 0.50 x 0.25, glare pixels and full-width dark rows
    // (spectacle frame rims) left out
    EYE_FEAT_STD_R = 3,
    EYE_FEAT_VGRAD_R = 4,
    EYE_FEAT_DARK_R = 5,
    // trained CNN (training/train_eye.py): probability that the eye is closed
    EYE_FEAT_CNN = 6,
    EYE_FEAT_COUNT = 7
} eye_feat_t;

typedef struct {
    double n;
    double mean;
    double m2;
} eye_stat_t;

typedef struct {
    eye_stat_t open[EYE_FEAT_COUNT];
    eye_stat_t closed[EYE_FEAT_COUNT];
} eye_calib_t;

typedef struct {
    int ok;
    int feat;           // eye_feat_t chosen
    float thr;          // midpoint between open and closed means
    float hyst;         // half width of the dead band
    int closed_below;   // 1: value < thr means closed
    float sep;          // |mu_open - mu_closed| / (sd_open + sd_closed)
    float mu_open;
    float mu_closed;
} eye_model_t;

void eye_calib_reset(eye_calib_t *c);
void eye_calib_add(eye_calib_t *c, int closed, const float f[EYE_FEAT_COUNT]);
float eye_stat_sd(const eye_stat_t *s);
// Picks the feature with the best separation. Returns 1 on success.
int eye_calib_pick(const eye_calib_t *c, int min_samples, float hyst_frac, eye_model_t *out);

typedef enum {
    DROWSY_AWAKE = 0,
    DROWSY_SUSPECT = 1,
    DROWSY_ALARM = 2,
    DROWSY_NO_FACE = 3,
    DROWSY_WARN = 4 // eyes open now, but PERCLOS over the last minute is high (early drowsiness)
} drowsy_state_t;

typedef struct {
    uint32_t suspect_ms;     // eyes closed this long -> SUSPECT (soft beep later)
    uint32_t alarm_ms;       // eyes closed this long -> ALARM (X, D-005)
    uint32_t reopen_ms;      // eyes open this long to leave ALARM
    uint32_t face_grace_ms;  // short face loss keeps the closed timer running
    uint32_t no_face_ms;     // face lost this long -> NO_FACE
    float perclos_warn;      // PERCLOS at or above this -> WARN (0 = off); leaves 0.03 below
    uint32_t perclos_min_ms; // face time needed in the window before WARN is allowed
} drowsy_params_t;

#define DROWSY_PERCLOS_BUCKETS 60

typedef struct {
    drowsy_params_t p;
    eye_model_t m;
    drowsy_state_t state;
    int eye_closed;
    int have_closed_since, have_open_since, have_face;
    uint32_t closed_since, open_since, last_face, last_update;
    int have_update;
    uint32_t bucket_start;
    int bucket_idx;
    uint32_t closed_acc[DROWSY_PERCLOS_BUCKETS];
    uint32_t total_acc[DROWSY_PERCLOS_BUCKETS];
} drowsy_t;

void drowsy_init(drowsy_t *d, const drowsy_params_t *p, const eye_model_t *m);
drowsy_state_t drowsy_update(drowsy_t *d, uint32_t now_ms, int face_ok, float value);
uint32_t drowsy_closed_ms(const drowsy_t *d, uint32_t now_ms);
float drowsy_perclos(const drowsy_t *d);
uint32_t drowsy_perclos_cover_ms(const drowsy_t *d); // face time inside the PERCLOS window
const char *drowsy_state_name(drowsy_state_t s);
const char *eye_feat_name(int f);

#ifdef __cplusplus
}
#endif
