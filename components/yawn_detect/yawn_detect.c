/* Feature 006: yawn episodes (see yawn_detect.h). */
#include "yawn_detect.h"

#include <stddef.h>

bool yawn_config_valid(const yawn_config_t *c)
{
    if (c == NULL) return false;
    if (!(c->on_thr > 0.0f && c->on_thr < 1.0f && c->off_thr > 0.0f && c->off_thr <= c->on_thr)) return false;
    if (c->min_ms == 0U || c->max_ms <= c->min_ms || c->gap_ms == 0U) return false;
    if (!(c->mean_thr >= c->off_thr && c->mean_thr < 1.0f)) return false;
    if (!(c->busy_max > 0.0f && c->busy_max < 1.0f) || c->busy_ms <= c->max_ms) return false;
    return true;
}

void yawn_init(yawn_detect_t *y, const yawn_config_t *c)
{
    y->config = *c;
    y->open = false;
    y->open_since_ms = 0U;
    y->last_open_ms = 0U;
    y->p_sum = 0.0f;
    y->n = 0U;
    y->busy = 0.0f;
    y->seen = false;
    y->read_ms = 0U;
    y->yawns = 0U;
    y->too_long = 0U;
    y->refused = 0U;
}

bool yawn_countable(const yawn_detect_t *y)
{
    return y->busy <= y->config.busy_max;
}

/* dt ms with an open or a closed mouth go into the fading mean */
static void add_busy(yawn_detect_t *y, uint64_t dt, bool open)
{
    const float w = dt < y->config.busy_ms ? (float)dt / (float)y->config.busy_ms : 1.0f;
    y->busy += w * ((open ? 1.0f : 0.0f) - y->busy);
}

static bool finish(yawn_detect_t *y, uint32_t *duration_ms)
{
    const uint64_t dur = y->last_open_ms - y->open_since_ms;
    bool yawn = false;
    y->open = false;
    if (dur >= y->config.min_ms && dur <= y->config.max_ms) {
        yawn = yawn_countable(y) && y->p_sum >= y->config.mean_thr * (float)y->n;
        if (yawn && y->yawns < UINT32_MAX) y->yawns++;
        if (yawn && duration_ms != NULL) *duration_ms = (uint32_t)dur;
        if (!yawn && y->refused < UINT32_MAX) y->refused++;
    }
    if (dur > y->config.max_ms && y->too_long < UINT32_MAX) y->too_long++;
    add_busy(y, dur, true); /* yawns as well: nobody yawns half of the time */
    return yawn;
}

bool yawn_frame(yawn_detect_t *y, float p, uint64_t at_ms, uint32_t *duration_ms)
{
    if (y->seen && at_ms < y->read_ms) return false; /* out of order */
    /* time since the last reading; a longer pause says nothing about the mouth */
    const uint64_t since = y->seen ? at_ms - y->read_ms : 0U;
    const uint64_t dt = since < y->config.gap_ms ? since : y->config.gap_ms;
    if (p >= 0.0f) {
        y->seen = true;
        y->read_ms = at_ms;
    }
    if (!y->open) {
        if (p >= 0.0f) add_busy(y, dt, p >= y->config.off_thr);
        if (p >= y->config.on_thr) {
            y->open = true;
            y->open_since_ms = at_ms;
            y->last_open_ms = at_ms;
            y->p_sum = p;
            y->n = 1U;
        }
        return false;
    }
    if (p >= y->config.off_thr) {
        y->last_open_ms = at_ms;
        y->p_sum += p;
        y->n++;
        return false;
    }
    /* closed or no reading: the yawn ends once the gap is long enough */
    if (at_ms - y->last_open_ms >= y->config.gap_ms) return finish(y, duration_ms);
    return false;
}
