#ifndef ALERT_SERVICE_H
#define ALERT_SERVICE_H

/* Feature 002: runs the alert state machine in its own task, drives the speaker and LED, and (bench
 * mode) reads mock commands from the console. Every call here returns at once (FR-011): observations
 * go through a queue, log lines through a separate low-priority logger task that drops lines when full. */

#include "alert_logic.h"

void alert_service_start(void);

/* Non-blocking; code and cause must be string literals or otherwise outlive the service. The time
 * stamp is taken when the alert task takes the observation, so the logic sees monotonic times. */
void alert_service_post(alert_obs_kind_t kind, alert_source_t source, const char *code, const char *cause);

/* Called by the camera supervisor for each valid frame (lets a bench CAMERA RECOVERED be accepted). */
void alert_service_note_valid_frame(void);

#endif
