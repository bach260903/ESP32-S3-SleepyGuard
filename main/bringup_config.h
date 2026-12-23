#ifndef BRINGUP_CONFIG_H
#define BRINGUP_CONFIG_H

/* Single source for feature 001 application parameters. Hardware GPIOs are
 * kept separately in board_pins.h. */
#define BRINGUP_FRAME_WIDTH 320U
#define BRINGUP_FRAME_HEIGHT 240U
#define BRINGUP_FRAME_BYTES (BRINGUP_FRAME_WIDTH * BRINGUP_FRAME_HEIGHT * 2U)
#define BRINGUP_CAMERA_FRAME_SIZE FRAMESIZE_QVGA
#define BRINGUP_CAMERA_PIXEL_FORMAT PIXFORMAT_RGB565
#define BRINGUP_CAMERA_FB_COUNT 2U
/* Requested frequency. esp32-camera 2.1.9 on S3 uses 160 MHz / floor(160 MHz /
 * request). D-017 (2026-12-14): 20 MHz = divider 8 exactly. At ~26.667 MHz
 * (divider 6, the old 24 MHz request) and with CONFIG_CAMERA_PSRAM_DMA on, frames
 * garbled once ESP-DL ran; 20 MHz with PSRAM DMA off (copy mode, see
 * sdkconfig.defaults) stayed clean under the AI load in spike 003. */
#define BRINGUP_CAMERA_XCLK_HZ 20000000U
#define BRINGUP_CAMERA_XCLK_DIV (160000000U / BRINGUP_CAMERA_XCLK_HZ)
/* Practical profile: full field, original 2x binning, QVGA. Same PLL/HTS/VTS
 * registers as full_sys53_p17 (29.6 FPS at 26.667 MHz); at 20 MHz the sensor
 * runs SYSCLK 40 MHz, PCLK 13.333 MHz, about 22 FPS. */
#define BRINGUP_CAMERA_PLL_MULTIPLIER 16
#define BRINGUP_CAMERA_PLL_PREDIV 2
#define BRINGUP_CAMERA_PCLK_DIV 6
#define BRINGUP_CAMERA_SUBSAMPLE 0x31
#define BRINGUP_CAMERA_HTS 2300
#define BRINGUP_CAMERA_VTS 783
#define BRINGUP_CAMERA_GRAB_MODE CAMERA_GRAB_WHEN_EMPTY
#define BRINGUP_CAMERA_JPEG_QUALITY 12U
#define BRINGUP_CAMERA_EVENT_QUEUE_DEPTH 16U
#define BRINGUP_CAMERA_WORKER_STACK_BYTES 20480U /* feature 004: ESP-DL runs in the worker (spike: 20 KB) */
#define BRINGUP_CAMERA_WORKER_PRIORITY 5U
#define BRINGUP_SUPERVISOR_POLL_MS 100U
#define BRINGUP_CAMERA_NULL_RETRY_MS 20U
#define BRINGUP_STOP_WAIT_LIMIT_MS 15000U
#define BRINGUP_RECOVERY_WAIT_PERIOD_MS 5000U
#define BRINGUP_FAULT_DELAY_MS 6000U

#define BRINGUP_INITIAL_INIT_ATTEMPTS 3U
#define BRINGUP_RECOVERY_ATTEMPTS 3U
#define BRINGUP_CONSECUTIVE_INVALID_LIMIT 3U
#define BRINGUP_FRAME_LOSS_TIMEOUT_MS 5000U
#define BRINGUP_RECOVERY_FIRST_FRAME_TIMEOUT_MS 5000U
#define BRINGUP_STABLE_RESET_MS 60000U
#define BRINGUP_FRAME_REPORT_PERIOD_MS 5000U
#define BRINGUP_FAULT_REPORT_PERIOD_MS 5000U

/* Feature 008, D-027: face zoom (only with CONFIG_BRINGUP_FACE_ZOOM; components/view_frame). Lengths are
 * pixels of the whole-field picture, or eye distances. */
#define VIEW_ZOOM 1.6f             /* 1280 x 960 of 2048 x 1536 sensor pixels: exactly 2:1 after the binning */
#define VIEW_MAX_EYE_DIST 36.0f    /* a face this close has enough pixels without it */
#define VIEW_BELOW_EYES 0.9f       /* middle of the near view below the eyes: heads mostly move down */
#define VIEW_EDGE_SIDE 1.4f        /* the eyes keep this distance to the edges of the near view */
#define VIEW_EDGE_UP 1.1f
#define VIEW_EDGE_DOWN 2.0f
#define VIEW_STEADY 0.6f           /* a face that moves more than this is not enlarged yet */
#define VIEW_SETTLE_MS 400U
#define VIEW_EDGE_MS 250U
#define VIEW_LOST_MS 500U          /* face gone from the near view: whole field again */
#define VIEW_REST_MS 30000U        /* after two near views that never showed the face */
#define VIEW_GAP_MS 300U           /* missed pictures up to this long: still the same steady face */
#define VIEW_JUDGE_MS 1500U        /* a face that has waited this long for its near view is judged as it is */
#define VIEW_HOME_DIST 2.5f        /* only a face this close to the driver's place is enlarged */
#define VIEW_RECHECK_MS 15000U     /* before the driver's place is known: whole field again after this */

/* Feature 002 alert controller: the one place for alert thresholds (D-005) and timing. */
#define ALERT_SUSPECT_MS 750U       /* continuous closure before SUSPECT (sparse beep) */
#define ALERT_ALARM_MS 1500U        /* continuous closure before ALARM (X of D-005) */
#define ALERT_FAULT_REPEAT_MS 5000U /* camera fault pattern and ALERT_FAULT log period */
#define ALERT_TICK_MS 20U           /* longest gap between output updates (at most 50) */
#define ALERT_ALARM_MAX_MS 60000U   /* ALARM sounds at most 1 minute per closure, then stops by itself */
#define ALERT_FACE_LOST_ALARM_MS 5000U /* D-018: face lost during SUSPECT/ALARM this long -> own pattern */
#define ALERT_TONE_HZ 2000U         /* passive speaker tone (D-013) */
#define ALERT_TONE_DUTY 128U        /* 50% of the 8-bit LEDC duty */
#define ALERT_QUEUE_DEPTH 16U
#define ALERT_TASK_PRIORITY 6U      /* above the camera worker (5): tiny work, keeps the beep timing */
#define ALERT_TASK_STACK_BYTES 4096U
#define ALERT_LOG_QUEUE_DEPTH 32U
#define ALERT_LOG_TASK_PRIORITY 1U
#define ALERT_LOG_TASK_STACK_BYTES 3072U
#define ALERT_INPUT_POLL_MS 20U
#define ALERT_HEALTH_PERIOD_MS 5000U /* ALERT_HEALTH line: alert loop gaps and dropped lines */
#define ALERT_INPUT_TASK_PRIORITY 2U
#define LIVE_LEASE_S 60U            /* feature 009: live numbers stop this long after the last LIVE ON */
#define LIVE_EVERY_MS 90U
#define ALERT_INPUT_TASK_STACK_BYTES 3072U

/* Feature 004 eye decision (components/eye_decision, research R4): the one place for these values. */
#define EYE_CLOSED_THRESHOLD 0.55f /* mean p(closed) of both eyes at or above this -> CLOSED; until the driver's own level
                                    * is known (LEVEL_*, D-034), and if its settings were invalid */
#define EYE_HYSTERESIS 0.10f       /* back to OPEN below the threshold minus this, less when the open eyes read close to it */
#define EYE_FACE_LOST_MS 2000U     /* no face this long -> NO_FACE (shorter gaps keep the last state) */
#define EYE_BROKEN_RUN_FAULT 5U    /* consecutive garbled frames -> CAMERA_FAULT FRAME_GARBLED */
#define EYE_BROKEN_CLEAR_MS 1000U  /* clean frames this long after it -> CAMERA_RECOVERED */

/* Feature 004 face pipeline (components/face_eye), the values measured in spike 003 (2026-12-14) */
#define FACE_MSR_SCORE 0.5f
#define FACE_MSR_NMS 0.5f
#define FACE_MNP_SCORE 0.5f
#define FACE_MNP_NMS 0.5f
#define FACE_ESPDET_SCORE 0.3f      /* fallback detector, reference project value */
#define FACE_ESPDET_NMS 0.7f
#define FACE_TRACK_EXPAND 1.00f     /* tracking candidate = remembered box size (no rescaling) */
#define FACE_TRACK_MIN_SCORE 0.60f  /* MNP score needed to keep or accept a face */
#define FACE_VERIFY_MS 1000U        /* full re-detection this often while tracking */
#define FACE_VERIFY_MAX_MISS 2U     /* drop the track after this many missed re-detections in a row */
#define FACE_SCALE_MIN 0.70f        /* tracked eye distance / box size within [MIN, MAX] x the ratio */
#define FACE_SCALE_MAX 1.40f        /*   at the last full detection */
#define FACE_KP_SMOOTH 0.50f        /* keypoint smoothing while tracking (1 = none) */
#define FACE_EYE_CROP_K 0.80f       /* eye crop side = K x eye distance (train_eye.py) */
/* feature 008: the eye crop follows the longer of the eye distance and (eye line to mouth line) / RATIO: a
 * turned head shortens the eye distance only, and the crop with it (22 px straight, 13 px turned) */
#define FACE_EYE_MOUTH_RATIO 1.05f
#define FACE_EYE_CROP_MAX_GROW 1.00f /* at most this many times the crop by the eye distance (1: no growth) */
#define FACE_EYE_MIN_DIST_PX 14.0f  /* smaller faces give no usable eye crop */
#define FACE_EYE_SELFTEST_MAX_ERR 0.5f /* eye CNN self-test: worst |logit error| allowed */
#define FACE_MOUTH_DOWN_K 0.25f     /* feature 006: mouth crop centre below the mouth corners (x eye distance) */
#define FACE_MOUTH_CROP_K 1.30f     /* mouth crop side = K x eye distance (train_yawn.py) */
/* feature 006: yawn episodes from p(yawning) (components/yawn_detect) */
#define YAWN_ON_THR 0.60f
#define YAWN_OFF_THR 0.40f
#define YAWN_MIN_MS 1500U
#define YAWN_MAX_MS 8000U
#define YAWN_GAP_MS 400U
#define YAWN_MEAN_THR 0.80f         /* D-032: mean p during a yawn, at least (labelled yawns: 0.88 to 0.97) */
#define YAWN_BUSY_MAX 0.25f         /* the mouth was open this share of the time before it, at most (labelled: 0.06) */
#define YAWN_BUSY_MS 30000U         /* time constant of that share */
#define CROP_CAPTURE_EVERY_MS 150U /* D-024 capture build: eye and mouth crops at most about 6 times a second */
#define FRAME_BROKEN_DIFF 18        /* mean |luma change| vs the previous frame (80x60) = garbled */
#define FRAME_BROKEN_ROW_JUMP 30    /* row-mean jump that marks a torn row */
#define FRAME_BROKEN_ROWS 3         /* torn rows per frame = garbled */

/* feature 007 (D-026): BOOT button: press = silence the running alarm, hold = calibrate the eyes again */
#define BUTTON_POLL_MS 10U
#define BUTTON_DEBOUNCE_MS 30U
#define BUTTON_HOLD_MS 2000U
#define BUTTON_TASK_STACK_BYTES 3072U
#define BUTTON_TASK_PRIORITY 2U

/* Feature 011, D-034: the watch starts by itself and the threshold follows the driver (components/eye_calib/eye_auto) */
#define START_STEADY_MS 3000U        /* sitting still this long with open eyes: the first driving posture, 3 beeps */
#define START_GAP_MS 400U
#define START_WAIT_MS 15000U         /* readable eyes, but not still or not open: watched all the same after this */
#define START_SAME 0.35f             /* still: within this many eye distances */
#define START_MAX_P 0.60f            /* open: the readings are below this in the mean */
#define LEVEL_TAU_MS 60000U          /* how the open eyes read: over about the last minute */
#define LEVEL_QUANTILE 0.40f         /* this share of the readings lies below that level */
#define LEVEL_CLOSED_WEIGHT 0.25f    /* readings during a closure count for this much */
#define LEVEL_CLOSED 0.92f           /* closed eyes, looking ahead: 0.95 to 0.96 (day, evening), 0.83 in the worst run */
#define LEVEL_AT 0.60f               /* threshold = open + 0.60 x (closed - open): with it the labelled runs lose no
                                      * closure against the middle, and open eyes behind glasses, lowered to a screen or
                                      * in a turned head (0.3 to 0.6), stay open (reports/011-auto-start) */
/* D-035: a closure is sure when its readings are near those of closed eyes; else they may be half-open eyes behind glasses,
 * in bad light or lowered to a screen, and it has to last longer */
#define SURE_AT 0.60f                /* sure: mean reading from this far on the way from the threshold to the closed eyes */
#define SURE_MEAN_MS 1000U           /* the mean of this much of the closure */
#define DOUBT_HOLD_MS 2500U          /* in doubt for this long: a closure too, the alarm comes after 2.5 + 1.5 s */
#define LEVEL_REPORT 0.05f           /* log and trip recorder: when the threshold has moved this far */

/* Feature 004, D-019: the guided two-state calibration (components/eye_calib), only on request: BOOT button held */
#define CALIB_FACE_STEADY_MS 1000U   /* eyes readable this long before the first cue */
#define CALIB_OPEN_MS 5000U          /* 1 beep: eyes open */
#define CALIB_OPEN_SETTLE_MS 1000U   /* not used for the median: reaction time */
#define CALIB_CLOSED_MS 2500U        /* 2 beeps: eyes closed (about 2 s after reacting), then 3 beeps */
#define CALIB_CLOSED_SETTLE_MS 900U
#define CALIB_MIN_OPEN_FRAMES 12U    /* D-028: enough also when only every third picture shows a face */
#define CALIB_MIN_CLOSED_FRAMES 5U
#define CALIB_MIN_SEPARATION 0.15f   /* median closed - median open needed */
#define CALIB_THR_MIN 0.20f
#define CALIB_THR_MAX 0.80f
#define CALIB_AT LEVEL_AT            /* the threshold lies this far from the open to the closed eyes */
#define CALIB_MAX_ATTEMPTS 3U        /* then the D-025 fallback below, or EYE_CLOSED_THRESHOLD */
#define CALIB_MAX_OPEN 0.35f         /* D-025: open eyes above this: attempt refused (open_high) */
#define CALIB_FALLBACK_MARGIN 0.15f  /* D-025: after 3 failures threshold = open eyes 90 % point + this */
#define CALIB_FALLBACK_MIN 0.25f
#define CALIB_RETRY_PAUSE_MS 2000U
#define CALIB_GRACE_MS 1000U         /* monitoring starts this long after the 3 beeps */
#define CALIB_STEADY_GAP_MS 400U     /* D-028: missed pictures up to this long do not restart the steady time */
#define CALIB_WAIT_MS 20000U         /* D-028: a calibration that cannot begin gives up after this */

/* Feature 004, D-020: posture against the calibrated driving posture (components/posture_gate).
 * AWAY (body moved, e.g. looking down at a phone): eyes that look closed there are held back for a while
 * (a glance at a phone reads as closed eyes). NOD (head tips forward or sideways): a dozing sign, never AWAY. */
#define POSTURE_MAX_DY 0.40f          /* |eye midpoint y - base| / base eye distance above this: AWAY */
#define POSTURE_MAX_DX 0.60f          /* the same sideways */
#define POSTURE_MIN_SCALE 0.50f       /* eye distance / base below this: AWAY. Low on purpose: a dropping
                                       * head also looks smaller (0.52-0.66 in the posture run of 2026-12-15) */
#define POSTURE_MAX_SCALE 1.30f       /* above this (moved forward): AWAY */
#define POSTURE_TIP_PITCH 0.85f       /* pitch / base pitch below this: NOD */
#define POSTURE_TILT_ROLL_DEG 20.0f   /* eye line tilted more than this from the base: NOD */
#define POSTURE_MAX_YAW 0.25f         /* D-030: |yaw - base| above this: the head is turned, AWAY. Looking ahead it stayed
                                       * within 0.13 in 9 of 10 pictures, turned heads gave 0.35 to 0.57 */
#define EYE_AWAY_CANCEL_MS 700U       /* closures younger than this are cancelled when AWAY (the eyes lower
                                       * just before the body moves: 45-495 ms in the posture runs); below
                                       * ALERT_SUSPECT_MS, so a cancelled closure never sounds */
#define EYE_AWAY_HOLD_MS 5000U        /* closed-looking eyes while AWAY are held back at most this long, then
                                       * they count: an alarm comes at the latest 5 + 1.5 s into a look down */

/* D-028: the driving postures of a trip (components/posture_gate): a posture kept with open eyes is a driving
 * posture too, and a face far from all of them is somebody else */
#define POSTURE_KEEP_MS 30000U
#define POSTURE_GAP_MS 3000U          /* mirror, speedometer: does not interrupt it */
#define POSTURE_SAME 0.35f            /* eye distances */
#define POSTURE_MIN_OPEN 0.50f        /* share of open readings; looking at a phone gave 0.09 to 0.20 (runs of
                                       * 2026-12-15), a very sleepy driver with misread glasses has 0.6 or more */
#define POSTURE_FAR_DIST 3.0f         /* eye distances, about 19 cm */
#define POSTURE_FAR_MS 20000U         /* only such a face for this long: the camera has moved, judge it */
/* the sixth value is ALERT_SUSPECT_MS: a closure that is sounding goes on when the driver leaves the view */

/* Feature 010, D-031: the trips in numbers in the flash of the board (main/trip_service.c, partitions.csv "trips") */
#define TRIP_PARTITION_SUBTYPE 0x40
#define TRIP_AHEAD_S 10800U           /* erased flash for so many seconds of recording is kept ready (3 h, 43 sectors) */
#define TRIP_BOOT_ERASE_MS 4000U      /* at the start, before the camera: not longer than this */
#define TRIP_ERASE_PAUSE_MS 60U       /* deleting everything: the others work between two sectors */
#define TRIP_QUEUE_DEPTH 64U          /* about a minute of records while the flash is busy */
#define TRIP_TASK_PRIORITY 1U
#define TRIP_TASK_STACK_BYTES 4096U

/* Feature 005, D-021: drowsiness over minutes (components/drowsy_monitor). Starting values from the
 * literature (PERCLOS 12 % over 3 min: AAA 2018 and the CMU/FMCSA system; a break every 2 h; Euro NCAP:
 * microsleep 1-2 s), relative to the driver's own first 3 minutes after calibration so that camera misreads
 * are not taken for drowsiness. Not yet tuned on real driving data. */
#define DROWSY_PERCLOS_WINDOW_S 180U  /* PERCLOS window */
#define DROWSY_MIN_COVERAGE 0.5f      /* at least half of its seconds need usable frames */
#define DROWSY_PERCLOS_L1 0.12f       /* level 1 at max(12 %, start + 6 points) */
#define DROWSY_PERCLOS_L1_DELTA 0.06f
#define DROWSY_PERCLOS_L2 0.20f       /* level 2 at max(20 %, start + 12 points) */
#define DROWSY_PERCLOS_L2_DELTA 0.12f
#define DROWSY_PERCLOS_MAX_BASE 0.25f /* start above 25 %: the camera cannot judge PERCLOS for this driver */
#define DROWSY_LONG_CLOSURE_MS 500U   /* closures from 0.5 s up to a microsleep are long blinks */
#define DROWSY_LONG_WINDOW_MS 300000U /* 3 long blinks in 5 min: level 1 */
#define DROWSY_LONG_L1_COUNT 3U
#define DROWSY_MICRO_WINDOW_MS 900000U /* 1 microsleep (alarmed closure) in 15 min: level 1, 2: level 2 */
#define DROWSY_MICRO_L2_COUNT 2U
#define DROWSY_DRIVE_BREAK_MS 7200000U /* 2 h without a rest: level 1 (break every 2 h) */
#define DROWSY_REST_MS 900000U        /* no face for 15 min = a rest: the trip starts again */
#define DROWSY_L1_REPEAT_MS 300000U   /* level-1 advice again every 5 min */
#define DROWSY_L2_REPEAT_MS 120000U   /* level-2 advice again every 2 min */
#define DROWSY_YAWN_WINDOW_MS 900000U /* feature 006: 3 yawns in 15 min: level 1 (starting value, to tune) */
#define DROWSY_YAWN_L1_COUNT 3U

#define BRINGUP_PSRAM_EXPECTED_BYTES (8U * 1024U * 1024U)
#define BRINGUP_PSRAM_TEST_BYTES BRINGUP_FRAME_BYTES
#define BRINGUP_FLASH_EXPECTED_BYTES (16U * 1024U * 1024U)

#endif
