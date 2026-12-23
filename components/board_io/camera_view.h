#ifndef CAMERA_VIEW_H
#define CAMERA_VIEW_H

/* Feature 008, D-027 (CONFIG_BRINGUP_FACE_ZOOM): the sensor side of components/view_frame. Every function is
 * called from the camera worker only, except camera_view_set_home and camera_view_hold_wide (any task). */

#include <stdbool.h>
#include <stdint.h>

#include "bringup_camera.h"
#include "esp_camera.h"

/* After each sensor start: whole field, nothing pending. */
void camera_view_start(sensor_t *sensor, uint64_t now_ms);

/* Where the driver's eyes are, in whole-field pixels (from the detect service): only a face there is enlarged. */
void camera_view_set_home(bool known, float cx, float cy, float d);

/* Bench: keep the whole field (any task), see view_hold_wide(). */
void camera_view_hold_wide(bool hold);

/* False after a window could not be set nor taken back: the pictures cannot be trusted, restart the camera. */
bool camera_view_ok(void);

/* True: do not analyse this picture, it began before the last window was in place. */
bool camera_view_drop(const camera_fb_t *frame);

/* Changes with every new window: the analyzer forgets its face track. */
unsigned camera_view_epoch(void);

/* After the analysis of a picture: turns its positions into whole-field pixels, marks eyes that are about to
 * be enlarged as not readable, and sets a new window when it is time. */
void camera_view_analysed(sensor_t *sensor, bringup_frame_analysis_t *a, uint64_t at_ms);

/* CONFIG_BRINGUP_VIEW_BENCH: checks the windows for the first seconds. broken: the analyzer called this picture
 * torn. True while it runs: the picture is used up. */
bool camera_view_bench(sensor_t *sensor, const camera_fb_t *frame, bool broken);

#endif
