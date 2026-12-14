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
#define BRINGUP_CAMERA_WORKER_STACK_BYTES 6144U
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
#define ALERT_INPUT_TASK_STACK_BYTES 3072U

/* Feature 004 eye decision (components/eye_decision, research R4): the one place for these values. */
#define EYE_CLOSED_THRESHOLD 0.80f /* mean p(closed) of both eyes at or above this -> CLOSED */
#define EYE_HYSTERESIS 0.10f       /* back to OPEN below 0.70 */
#define EYE_FACE_LOST_MS 2000U     /* no face this long -> NO_FACE (shorter gaps keep the last state) */
#define EYE_BROKEN_RUN_FAULT 5U    /* consecutive garbled frames -> CAMERA_FAULT FRAME_GARBLED */
#define EYE_BROKEN_CLEAR_MS 1000U  /* clean frames this long after it -> CAMERA_RECOVERED */

#define BRINGUP_PSRAM_EXPECTED_BYTES (8U * 1024U * 1024U)
#define BRINGUP_PSRAM_TEST_BYTES BRINGUP_FRAME_BYTES
#define BRINGUP_FLASH_EXPECTED_BYTES (16U * 1024U * 1024U)

#endif
