#ifndef TRIP_SERVICE_H
#define TRIP_SERVICE_H

/* Feature 010 (D-031): records the trips in numbers in the flash of the board (components/trip_log), for drives without
 * a PC. Never a picture. A task of the lowest priority does the writing; every call below returns at once and drops the
 * record when that task is behind, so the monitoring never waits for the flash.
 * CONFIG_BRINGUP_TRIP_LOG=n: nothing of it is built in. */

#include <stdbool.h>
#include <stdint.h>

#include "sdkconfig.h"
#include "trip_log.h"

#if CONFIG_BRINGUP_TRIP_LOG
/* Before the camera starts: finds the end of the log and erases room for the next hours (writing needs erased flash, and
 * erasing stops both processors for some 50 ms a sector). */
void trip_service_start(void);
/* Every analysed picture (supervisor task). */
void trip_service_frame(const trip_frame_t *f, uint64_t at_ms);
/* Something happened (any task). */
void trip_service_event(trip_event_t code, uint32_t a, uint32_t b, uint32_t c, uint32_t d);
/* Console: TRIP LIST, TRIP DUMP <number>, TRIP ERASE ALL. false: not one of these. */
bool trip_service_command(const char *cmd);
#else
static inline void trip_service_start(void) {}
static inline void trip_service_frame(const trip_frame_t *f, uint64_t at_ms) { (void)f; (void)at_ms; }
static inline void trip_service_event(trip_event_t code, uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    (void)code; (void)a; (void)b; (void)c; (void)d;
}
static inline bool trip_service_command(const char *cmd) { (void)cmd; return false; }
#endif

#endif
