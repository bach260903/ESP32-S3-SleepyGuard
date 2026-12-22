#ifndef BUTTON_SERVICE_H
#define BUTTON_SERVICE_H

/* Feature 007 (D-026): reads the BOOT button in a small low-priority task of its own, so the camera, the
 * detection and the alert loop never wait for it. Press -> ACK to the alert service, hold 2 s -> request a
 * new eye calibration. Returns false when the pin or the task could not be set up (the rest runs on). */

#include <stdbool.h>

bool button_service_start(void);

#endif
