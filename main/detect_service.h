#ifndef DETECT_SERVICE_H
#define DETECT_SERVICE_H

/* Feature 004: glue between the camera worker (face_eye analysis on each valid frame), the pure eye
 * decision and the feature 002 alert service. Serial lines: specs/004-face-eye-integration/contracts. */

#include <stdbool.h>
#include <stdint.h>

#include "bringup_camera.h"
#include "eye_auto.h"
#include "eye_calib.h"
#include "drowsy_monitor.h"
#include "eye_decision.h"
#include "posture_gate.h"

/* Main task, after alert_service_start and before the camera starts: loads the models (DETECT_READY),
 * registers the frame analyzer, and posts CAMERA_FAULT DETECTOR_INIT when a model is not usable. */
bool detect_service_start(void);

/* The frame analyzer registered with the camera worker (face_eye on each valid frame). */
void detect_service_analyze_frame(const uint8_t *rgb565, unsigned width, unsigned height, unsigned worker_index,
                                  bringup_frame_analysis_t *out);

/* D-019 calibration settings from bringup_config.h (shared with the eval mode). */
const eye_calib_config_t *detect_service_calib_config(void);

/* D-034: settings of the automatic start and of the running threshold (shared with the eval mode). */
const eye_auto_config_t *detect_service_auto_config(void);

/* Eye decision settings from bringup_config.h (shared with the eval mode, which runs the same decision). */
const eye_decision_config_t *detect_service_eye_config(void);

/* Feature 005, D-021: drowsiness monitor settings from bringup_config.h (shared with the eval mode). */
const drowsy_config_t *detect_service_drowsy_config(void);

/* D-020 posture gate settings from bringup_config.h, and the posture numbers of an analysed frame. */
const posture_gate_config_t *detect_service_posture_config(void);
const posture_learn_config_t *detect_service_posture_learn_config(void); /* D-028 */
posture_t detect_service_posture_of(const bringup_frame_analysis_t *a);

/* Supervisor, for each FRAME event while the camera is RUNNING. */
void detect_service_on_frame(const bringup_camera_event_t *event);

/* Supervisor, after it posted CAMERA_RECOVERED: start the eye decision afresh (and keep a model fault). */
void detect_service_camera_recovered(uint64_t at_ms);

/* Supervisor, with each FRAME_REPORT: one DETECT_REPORT line for the same window, then a new window. */
void detect_service_report(uint64_t at_ms);

#endif
