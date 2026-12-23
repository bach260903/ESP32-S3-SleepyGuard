#ifndef YAWN_DETECT_H
#define YAWN_DETECT_H

/* Feature 006: one yawn from the per-frame yawn probability of the mouth CNN (pure C, host tested).
 * A yawn is a wide-open mouth for 1.5-8 s (a yawn lasts about 3-6 s; talking and laughing open the mouth
 * only for short moments). Short dips and unreadable frames up to gap_ms do not end it.
 *
 * D-032: a yawn stands out. Somebody who eats, or rests a hand on the chin, gives readings all over the scale for
 * minutes; on 2026-12-23 that made 55 "yawns" in 21 minutes. So a yawn only counts when the mouth was mostly closed
 * before it (busy) and when the readings during it are clearly high (mean_thr). */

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
    float mean_thr;   /* mean of p during a yawn, at least (0.80; the labelled yawns had 0.88 to 0.97) */
    float busy_max;   /* share of the time before it with p at or above off_thr, at most (0.25) */
    uint32_t busy_ms; /* over about this long: the time constant of a fading mean (30000) */
} yawn_config_t;

typedef struct {
    yawn_config_t config;
    bool open;
    uint64_t open_since_ms;
    uint64_t last_open_ms;   /* last frame at or above off_thr while open */
    float p_sum;             /* of the frames at or above off_thr while open */
    uint32_t n;
    float busy;              /* fading share of the time with an open mouth */
    bool seen;               /* there was a reading before, at read_ms */
    uint64_t read_ms;
    uint32_t yawns;
    uint32_t too_long;
    uint32_t refused;        /* long enough, but the mouth was busy or the readings too low */
} yawn_detect_t;

bool yawn_config_valid(const yawn_config_t *c);
void yawn_init(yawn_detect_t *y, const yawn_config_t *c);
/* p < 0: no reading (no face, model off). Returns true once at the end of a counted yawn; then
 * *duration_ms (if not NULL) is its length. */
bool yawn_frame(yawn_detect_t *y, float p, uint64_t at_ms, uint32_t *duration_ms);
/* False while the mouth is too busy (eating, talking, a hand in front of it) for a yawn to be counted. */
bool yawn_countable(const yawn_detect_t *y);

#ifdef __cplusplus
}
#endif

#endif
