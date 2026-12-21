#ifndef YAWN_DETECT_H
#define YAWN_DETECT_H

/* Feature 006: one yawn from the per-frame yawn probability of the mouth CNN (pure C, host tested).
 * A yawn is a wide-open mouth for 1.5-8 s (a yawn lasts about 3-6 s; talking and laughing open the mouth
 * only for short moments). Short dips and unreadable frames up to gap_ms do not end it. */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float on_thr;     /* mouth counts as wide open at or above (0.6) */
    float off_thr;    /* and as closed again below (0.4) */
    uint32_t min_ms;  /* shortest yawn (1500) */
    uint32_t max_ms;  /* longer open mouths are not counted (8000) */
    uint32_t gap_ms;  /* dips or missing frames this long keep the yawn going (400) */
} yawn_config_t;

typedef struct {
    yawn_config_t config;
    bool open;
    uint64_t open_since_ms;
    uint64_t last_open_ms;   /* last frame at or above off_thr while open */
    uint32_t yawns;
    uint32_t too_long;
} yawn_detect_t;

bool yawn_config_valid(const yawn_config_t *c);
void yawn_init(yawn_detect_t *y, const yawn_config_t *c);
/* p < 0: no reading (no face, model off). Returns true once at the end of a counted yawn; then
 * *duration_ms (if not NULL) is its length. */
bool yawn_frame(yawn_detect_t *y, float p, uint64_t at_ms, uint32_t *duration_ms);

#ifdef __cplusplus
}
#endif

#endif
