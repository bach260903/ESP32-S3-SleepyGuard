#ifndef BRINGUP_CAMERA_H
#define BRINGUP_CAMERA_H

#include <stdbool.h>
#include <stdint.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

typedef enum {
    BRINGUP_CAMERA_READY,
    BRINGUP_CAMERA_INIT_FAILED,
    BRINGUP_CAMERA_FRAME,
    BRINGUP_CAMERA_STOPPED,
} bringup_camera_event_kind_t;

typedef enum {
    BRINGUP_FRAME_REASON_NONE,
    BRINGUP_FRAME_REASON_FB_GET_NULL,
    BRINGUP_FRAME_REASON_INVALID_SIZE,
} bringup_frame_reason_t;

/* Feature 004: result of the frame analyzer (numbers only, no image data). */
typedef struct {
    bool analyzed;     /* the analyzer ran on this valid frame */
    bool broken;       /* garbled-frame check failed */
    bool face;
    bool eye_ok;
    uint8_t mode;      /* face_mode_t of components/face_eye */
    float p_closed;
    float p_left;
    float p_right;
    float eye_dist_px;
    float ms;
    float eye_cx;      /* posture numbers, see face_eye_result_t */
    float eye_cy;
    float pitch;
    float mouth;
    float yaw;
    float roll_deg;
    float p_yawn;      /* feature 006: p(yawning), -1 without a face or the yawn model */
    float p_v2;        /* each eye model on its own, see face_eye_result_t */
    float p_v4;
    float zoom;        /* feature 008: of the picture (1: whole field); eye_dist_px, eye_cx and eye_cy are
                        * whole-field pixels whatever the zoom */
} bringup_frame_analysis_t;

/* Runs in the camera worker on each valid frame, before the frame buffer is returned. worker_index
 * changes when the pictures before this one say nothing about it: a new worker (camera restart), or a new
 * zoom window (feature 008). */
typedef void (*bringup_frame_analyzer_t)(const uint8_t *rgb565, unsigned width, unsigned height,
                                         unsigned worker_index, bringup_frame_analysis_t *out);

typedef struct {
    bringup_camera_event_kind_t kind;
    uint64_t at_ms;
    int raw_error;
    unsigned width;
    unsigned height;
    unsigned bytes;
    bool valid;
    bringup_frame_reason_t reason;
    bringup_frame_analysis_t analysis;
} bringup_camera_event_t;

/* The worker is the only caller of esp_camera_init/fb_get/fb_return/deinit. */
QueueHandle_t bringup_camera_start(unsigned attempt, bool recovery_phase);
void bringup_camera_request_stop(void);
/* Set once before the first bringup_camera_start; NULL = no analysis. */
void bringup_camera_set_analyzer(bringup_frame_analyzer_t analyzer);
/* Feature 008: where the driver's eyes are, in whole-field pixels: only a face there is enlarged by the face zoom
 * (does nothing without CONFIG_BRINGUP_FACE_ZOOM). known = false: not known. Any task. */
void bringup_camera_set_driver_place(bool known, float cx, float cy, float eye_dist);
/* Bench (labelled run): no face zoom while true. Any task; does nothing without CONFIG_BRINGUP_FACE_ZOOM. */
void bringup_camera_hold_wide(bool hold);

#endif
