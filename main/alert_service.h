#ifndef ALERT_SERVICE_H
#define ALERT_SERVICE_H

/* Feature 002: runs the alert state machine in its own task, drives the speaker and LED, and (bench
 * mode) reads mock commands from the console. Every call here returns at once (FR-011): observations
 * go through a queue, log lines through a separate low-priority logger task that drops lines when full. */

#include <stdbool.h>

#include "alert_logic.h"

void alert_service_start(void);

/* Non-blocking; code and cause must be string literals or otherwise outlive the service. The time
 * stamp is taken when the alert task takes the observation, so the logic sees monotonic times. */
void alert_service_post(alert_obs_kind_t kind, alert_source_t source, const char *code, const char *cause);

/* Feature 004, D-019: plays a calibration cue (non-blocking) if the alert is AWAKE or NO_FACE. */
void alert_service_cue(alert_cue_t cue);

/* Feature 004, D-019 and feature 007, D-026: asks for a new eye calibration (BOOT button held, or the bench
 * command CALIBRATE). The detect service takes the request with its next frame. */
void alert_service_request_calibration(void);
/* True once after a request. */
bool alert_service_take_calibrate_request(void);

/* Feature 009: true while a PC wants the live numbers (console command LIVE ON, repeated at least every minute;
 * LIVE OFF ends it at once), so nothing goes on being logged after the page has been closed. */
bool alert_service_live(void);
/* The phase of the alert state machine now (for the live numbers). */
alert_phase_t alert_service_phase(void);

/* Called by the camera supervisor for each valid frame (lets a bench CAMERA RECOVERED be accepted). */
void alert_service_note_valid_frame(void);

#endif
