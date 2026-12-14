// All spike thresholds in one place (D-005). ASCII only.
#pragma once

// ---- app mode ----
// 1 = AIM: LED on GPIO3 shows whether a face is seen, to point the camera. Runs forever.
// 0 = full guided test (camera A/B, eye calibration, free run).
#define SPIKE_APP_MODE_AIM       0
// 1 = DIAG (D-016, temporary), 2 = DIAG frame-size sweep: send the CNN eye crops and a small face thumbnail over USB for
// a short labelled run, to check the crops. Takes priority over the other modes.
#define SPIKE_APP_MODE_DIAG      0      // 2 = frame-size sweep, 3 = whole-frame snapshots, 4 = camera tuning (D-016)
#define SPIKE_TUNE_S             12     // seconds per camera config in the tuning sweep
#define SPIKE_TUNE_DIFF          18     // mean abs luma change vs previous frame that marks a garbled frame
#define SPIKE_TUNE_ROW_JUMP      30     // row-mean jump that marks a garbled row (3 or more per frame)
#define SPIKE_SNAP_N             3      // snapshots per frame size
#define SPIKE_SWEEP_S            12     // seconds per frame size
#define SPIKE_DIAG_PERIOD_MS     400
#define SPIKE_DIAG_CAMERA        CAM_DEFAULT

// ---- camera frame ----
// 1 = 640x480: detectors resize internally, the eye crop is cut from the full frame (twice the
// pixels per eye of 320x240). 0 = 320x240 with the production timing preset.
#define SPIKE_FRAME_VGA          0
// Camera clock. 2026-12-09 sweeps: 24 MHz and the production preset (26.7 MHz) gave garbled
// frames; 12 and 16 MHz were clean at 320x240 (640x480 at 16 MHz still had 1 bad frame in 6).
// Tuning 12:24 (camera only, no AI load): production preset (2x binning) at 20 MHz = 21.7 fps, clean.
// Tuning 22:17 and 22:20 WITH the face tracker + eye CNN running on every frame: the preset at 12/16/20
// MHz and the driver default at 20 MHz garble 85-98% of frames (shifted, torn rows). Only the driver
// default at 16 MHz stays clean (0 bad frames, 7.7-8.9 fps). Keep 16 MHz + driver default timings.
#define SPIKE_XCLK_HZ            16000000
#define SPIKE_CAM_MAX_BAD_PCT    2.0f   // phase 1 rejects a camera setup with more garbled frames
#define SPIKE_CAM_PSRAM_DMA      1      // 1 = DMA straight to PSRAM frame buffers, 0 = copy mode
#define SPIKE_GRAB_LATEST        0      // 0 = CAMERA_GRAB_WHEN_EMPTY (production setting)

// ---- LED (feature 002 pin probe: GPIO3, LED lights at level 1) ----
#define SPIKE_LED_GPIO           3
#define SPIKE_LED_ON_LEVEL       1
// ---- board speaker for cues (feature 002: GPIO2, PWM about 2 kHz) ----
#define SPIKE_BUZZER_GPIO        2
#define SPIKE_BUZZER_HZ          2000
#define SPIKE_BUZZER_DUTY        512    // of 1023: 50 %
#define SPIKE_BEEP_ON_MS         150
#define SPIKE_BEEP_OFF_MS        200
#define SPIKE_AIM_HOLD_MS        300    // keep the LED state through short misses
#define SPIKE_AIM_GOOD_DIST_PX   30.0f  // eye distance for a usable eye patch, at 320 px width (scaled)
#define SPIKE_AIM_CENTER_FRAC    0.30f  // face centre within +-30% of frame centre counts as centred

// ---- timing of the guided run ----
#define SPIKE_COUNTDOWN_S        8
#define SPIKE_CAM_SETTLE_MS      1500   // discard frames after camera init (AE/AWB settle)
#define SPIKE_CAM_PHASE_S        15     // seconds per camera variant
#define SPIKE_SEG_SETTLE_MS      1000   // ignore the first second of each eye segment
#define SPIKE_FREE_RUN_S         68     // free run length (cue table CUES in spike_main.cpp)
#define SPIKE_FREE_INTRO_MS      8000   // pause after the free-run instructions
#define SPIKE_CUE_WARN_S         3u     // on-screen heads-up before each closure / blink segment

// ---- face pipeline ----
#define SPIKE_MSR_SCORE          0.5f
#define SPIKE_MSR_NMS            0.5f
#define SPIKE_MNP_SCORE          0.5f
#define SPIKE_MNP_NMS            0.5f
#define SPIKE_ESPDET_SCORE       0.3f   // reference project uses 0.3 instead of 0.5
#define SPIKE_ESPDET_NMS         0.7f
#define SPIKE_TRACK_EXPAND       1.00f  // candidate = remembered box size (no rescaling while tracking)
#define SPIKE_TRACK_MIN_SCORE    0.60f  // MNP score needed to keep or accept a face
#define SPIKE_VERIFY_MS          1000   // full re-detection this often while tracking
#define SPIKE_VERIFY_MAX_MISS    2      // drop the track after this many missed re-detections in a row
#define SPIKE_SCALE_MIN          0.70f  // tracked eye distance / box size must stay within
#define SPIKE_SCALE_MAX          1.40f  //   [MIN, MAX] x the ratio at the last full detection

// ---- eye patch, relative to the distance between the eyes ----
#define SPIKE_EYE_PATCH_W        0.50f
#define SPIKE_EYE_PATCH_H        0.34f  // raw features
#define SPIKE_EYE_PATCH_H_R      0.25f  // robust features: narrower, keeps most of the frame rim out
#define SPIKE_GLARE_LUMA         240    // near-white pixel = lens reflection
#define SPIKE_GLARE_MAX          0.15f  // eye unreadable above this glare fraction
#define SPIKE_FRAME_ROW_FRAC     0.80f  // a row this dark across the patch is a frame rim, left out
#define SPIKE_EYE_CROP_K         0.80f  // CNN eye crop side = K x eye distance (train_eye.py HF_EYE_K 1.65)
#define SPIKE_KP_SMOOTH          0.50f  // keypoint smoothing while tracking (1 = none)
#define SPIKE_CNN_FIXED          1      // free run uses the CNN with a fixed threshold when it is built in
// 0 = models/eye_state.espdl (v3, 2026-12-10: 136k params, label smoothing), 1 = eye_state_v2.espdl
// (proven on the board 2026-12-09 noon). The other model is run as a shadow and logged (sh=...).
// 2026-12-14 board run (glasses, preset 20 MHz copy mode): v2 balanced 99.8% @0.80, v3 99.6% @0.82,
// both caught both 4 s closures with 0 false alarms; v3 costs 16.6 ms per eye against 5.3 ms -> keep v2.
#define SPIKE_CNN_PRIMARY        1
#define SPIKE_CNN_SHADOW         0      // 1 = also run the other model and log it (sh=...), costs CPU
#define SPIKE_CNN_THR            0.80f  // p(closed) threshold (2026-12-09: closed 0.98+-0.03, open 0.22+-0.22)
#define SPIKE_CNN_HYST           0.10f  // dead band around the threshold
#define SPIKE_EYE_MIN_DIST_PX    14.0f  // smaller faces give no usable eye patch

// ---- eye calibration and drowsiness state ----
#define SPIKE_CALIB_MIN_SAMPLES  20
#define SPIKE_HYST_FRAC          0.15f
#define SPIKE_SUSPECT_MS         500
#define SPIKE_ALARM_MS           1500   // X of D-005
#define SPIKE_REOPEN_MS          300
#define SPIKE_FACE_GRACE_MS      500
#define SPIKE_NO_FACE_MS         2000
#define SPIKE_PERCLOS_WARN       0.25f  // WARN level (early drowsiness); tune from logs, 0 = off
#define SPIKE_PERCLOS_MIN_MS     30000  // face time in the 60 s window before WARN may fire
