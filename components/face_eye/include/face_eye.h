#ifndef FACE_EYE_H
#define FACE_EYE_H

/* Feature 004: on-device face and eye analysis, ported from spike 003 (ESP-DL human_face_detect 0.5.3:
 * MSR+MNP with tracking, ESPDet-Pico fallback; eye CNN v2 on 32x32 grey crops rotated to the eye line).
 * Numbers only: nothing here keeps, prints or sends image data (D-009), except the D-024 training
 * capture below, which exists only in the labelled capture build. Not thread safe: call
 * face_eye_analyze from one task (the camera worker). */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool face_model_ok;  /* face detectors built and ran on a blank test image */
    bool eye_model_ok;   /* eye CNN loaded */
    bool selftest_ok;    /* eye CNN reproduced its training-time logits (worst error < 0.5) */
    float selftest_worst_err;
    bool yawn_model_ok;  /* feature 006: yawn CNN built in, loaded and its self-test passed */
    float yawn_selftest_err;
    unsigned load_ms;
} face_eye_status_t;

typedef enum {
    FACE_MODE_NONE = 0,
    FACE_MODE_TRACK = 1,  /* MNP around the last box */
    FACE_MODE_MSR = 2,    /* full detection MSR+MNP */
    FACE_MODE_ESPDET = 3, /* fallback ESPDet-Pico + MNP */
} face_mode_t;

typedef struct {
    bool broken;       /* garbled-frame check failed: the frame was not analysed */
    bool face;         /* face with five keypoints */
    bool eye_ok;       /* both eye crops ran through the CNN */
    uint8_t mode;      /* face_mode_t */
    float p_closed;    /* mean p(closed) of both eyes and both eye models (D-033), valid when eye_ok */
    float p_left;
    float p_right;
    float eye_dist_px; /* distance between the eye keypoints, 0 without a face */
    float ms;          /* analysis time of this frame */
    /* posture (with a face), for telling a head that drops (seatbelt holds the body) from a body
     * that moves (leaning to a phone, faking): numbers only */
    float eye_cx;      /* midpoint of the two eyes, pixels */
    float eye_cy;
    float pitch;       /* (nose y - eye line y) / eye distance: shrinks when the head tips forward */
    float mouth;       /* (mouth corners y - eye line y) / eye distance */
    float yaw;         /* (nose x - eye midpoint x) / eye distance: sign follows the turn */
    float roll_deg;    /* angle of the eye line: the head tilting sideways */
    float p_yawn;      /* feature 006: p(yawning) of the mouth crop, -1 without a face or the yawn model */
    float p_v2;        /* p(closed) of both eyes by each eye model on its own, for the bench logs */
    float p_v4;
} face_eye_result_t;

/* Loads the models and runs the self-tests (main task, before the camera starts). Returns true when
 * everything needed for decisions is usable. */
bool face_eye_init(face_eye_status_t *status);

/* Drops the face track and the previous-frame copy (call when a new camera worker starts). */
void face_eye_reset(void);

/* Analyses one RGB565 (big-endian) frame. Always fills out. */
void face_eye_analyze(const uint8_t *rgb565, unsigned width, unsigned height, face_eye_result_t *out);

/* Keypoints of the last analysed frame (left eye, left mouth corner, nose, right eye, right mouth corner: x, y);
 * zeros without a face, or outside the picture injection bench (CONFIG_BRINGUP_DETECT_INJECT). */
void face_eye_last_keypoints(int kp[10]);

/* D-024: grey crops for training, only in the labelled capture build (CONFIG_BRINGUP_DETECT_EVAL_CAPTURE;
 * elsewhere request does nothing and ready returns NULL). FACE_CAP_N x FACE_CAP_N pixels at 1.5 x the model
 * crop side, same centre and rotation: the central 32 x 32 is exactly what the model sees. One capture at a
 * time: request, wait for ready (the camera worker fills it on the next frame with a face), read, release. */
#define FACE_CAP_N 48
typedef struct {
    uint64_t at_ms;      /* when the frame was analysed */
    bool eyes;           /* left/right hold eye crops (eye distance large enough) */
    bool mouth;          /* mouth holds the mouth crop */
    float eye_dist_px;
    uint8_t left[FACE_CAP_N * FACE_CAP_N];  /* image-left eye (keypoint 0) */
    uint8_t right[FACE_CAP_N * FACE_CAP_N];
    uint8_t mouth_px[FACE_CAP_N * FACE_CAP_N];
} face_eye_capture_t;
void face_eye_capture_request(void);
const face_eye_capture_t *face_eye_capture_ready(void);
void face_eye_capture_release(void);

#ifdef __cplusplus
}
#endif

#endif
