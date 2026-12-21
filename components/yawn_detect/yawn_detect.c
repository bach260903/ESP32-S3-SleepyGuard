/* Feature 006: yawn episodes (see yawn_detect.h). */
#include "yawn_detect.h"

#include <stddef.h>

bool yawn_config_valid(const yawn_config_t *c)
{
    if (c == NULL) return false;
    if (!(c->on_thr > 0.0f && c->on_thr < 1.0f && c->off_thr > 0.0f && c->off_thr <= c->on_thr)) return false;
    if (c->min_ms == 0U || c->max_ms <= c->min_ms || c->gap_ms == 0U) return false;
    return true;
}

void yawn_init(yawn_detect_t *y, const yawn_config_t *c)
{
    y->config = *c;
    y->open = false;
    y->open_since_ms = 0U;
    y->last_open_ms = 0U;
    y->yawns = 0U;
    y->too_long = 0U;
}

static bool finish(yawn_detect_t *y, uint32_t *duration_ms)
{
    const uint64_t dur = y->last_open_ms - y->open_since_ms;
    y->open = false;
    if (dur >= y->config.min_ms && dur <= y->config.max_ms) {
        if (y->yawns < UINT32_MAX) y->yawns++;
        if (duration_ms != NULL) *duration_ms = (uint32_t)dur;
        return true;
    }
    if (dur > y->config.max_ms && y->too_long < UINT32_MAX) y->too_long++;
    return false;
}

bool yawn_frame(yawn_detect_t *y, float p, uint64_t at_ms, uint32_t *duration_ms)
{
    if (!y->open) {
        if (p >= y->config.on_thr) {
            y->open = true;
            y->open_since_ms = at_ms;
            y->last_open_ms = at_ms;
        }
        return false;
    }
    if (at_ms < y->last_open_ms) return false; /* out of order */
    if (p >= y->config.off_thr) {
        y->last_open_ms = at_ms;
        return false;
    }
    /* closed or no reading: the yawn ends once the gap is long enough */
    if (at_ms - y->last_open_ms >= y->config.gap_ms) return finish(y, duration_ms);
    return false;
}
