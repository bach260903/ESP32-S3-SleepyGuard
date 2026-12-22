/* Feature 005, D-021: drowsiness over minutes (see drowsy_monitor.h). */
#include "drowsy_monitor.h"

#include <stddef.h>
#include <string.h>

#define DROWSY_FACE_PRESENT_MS 5000U /* no cue while the face has been gone longer than this */
#define DROWSY_MIN_GAP_MS 60000U     /* a new level-1 cue never comes sooner than this after the last cue */
#define DROWSY_BASE_DEADLINE_MS 900000U /* the driver's own PERCLOS level is taken within the first 15 min only */

bool drowsy_config_valid(const drowsy_config_t *c)
{
    if (c == NULL) return false;
    if (c->perclos_window_s < 10U || c->perclos_window_s > DROWSY_MAX_WINDOW_S) return false;
    if (!(c->min_coverage > 0.0f && c->min_coverage <= 1.0f)) return false;
    if (!(c->perclos_l1 > 0.0f && c->perclos_l2 > c->perclos_l1 && c->perclos_l2 < 1.0f)) return false;
    if (!(c->perclos_l1_delta > 0.0f && c->perclos_l2_delta > c->perclos_l1_delta)) return false;
    if (!(c->perclos_max_base > 0.0f && c->perclos_max_base < 1.0f)) return false;
    if (c->long_closure_ms == 0U || c->microsleep_ms <= c->long_closure_ms) return false;
    if (c->long_window_ms == 0U || c->long_l1_count == 0U || c->long_l1_count > DROWSY_MAX_LONG) return false;
    if (c->micro_window_ms == 0U || c->micro_l2_count < 2U || c->micro_l2_count > DROWSY_MAX_MICRO) return false;
    if (c->drive_break_ms == 0U || c->rest_ms == 0U) return false;
    if (c->l1_repeat_ms < DROWSY_MIN_GAP_MS || c->l2_repeat_ms == 0U) return false;
    if (c->yawn_window_ms == 0U || c->yawn_l1_count == 0U || c->yawn_l1_count > DROWSY_MAX_YAWN) return false;
    return true;
}

static void clear_perclos(drowsy_monitor_t *m, uint64_t now_ms)
{
    m->perclos_ms = now_ms;
    m->last_sec = now_ms / 1000U;
    memset(m->buckets, 0, sizeof(m->buckets));
    m->base_valid = false;
    m->base_perclos = 0.0f;
    m->perclos_off = false;
}

static void clear_stats(drowsy_monitor_t *m, uint64_t now_ms)
{
    m->start_ms = now_ms;
    clear_perclos(m, now_ms);
    memset(m->long_end_ms, 0, sizeof(m->long_end_ms));
    m->n_long = 0U;
    m->long_head = 0U;
    memset(m->micro_end_ms, 0, sizeof(m->micro_end_ms));
    m->n_micro = 0U;
    m->micro_head = 0U;
    m->latched_l2 = false;
    m->level = 0;
    m->last_cue_ms = now_ms;
    m->last_cue_level = 0;
    m->closure_open = false;
    m->closure_counts = false;
    m->closure_start_ms = now_ms;
    memset(m->yawn_ms, 0, sizeof(m->yawn_ms));
    m->n_yawn = 0U;
    m->yawn_head = 0U;
}

void drowsy_init(drowsy_monitor_t *m, const drowsy_config_t *config, uint64_t now_ms)
{
    m->config = *config;
    m->started = true;
    m->last_face_ms = now_ms;
    m->rests = 0U;
    clear_stats(m, now_ms);
    m->last_cue_level = -1; /* no cue yet: the first one is not held back by DROWSY_MIN_GAP_MS */
}

void drowsy_recalibrated(drowsy_monitor_t *m, uint64_t now_ms)
{
    if (now_ms < m->start_ms) return;
    clear_perclos(m, now_ms);
    m->closure_open = false; /* a closure cut by the calibration is not a measurement */
    m->closure_counts = false;
}

/* moves the newest bucket to second sec, clearing the seconds in between */
static void advance(drowsy_monitor_t *m, uint64_t sec)
{
    const uint32_t w = m->config.perclos_window_s;
    if (sec <= m->last_sec) return;
    const uint64_t steps = sec - m->last_sec;
    if (steps >= w) {
        memset(m->buckets, 0, sizeof(m->buckets));
    } else {
        for (uint64_t k = 1U; k <= steps; k++) {
            m->buckets[(m->last_sec + k) % w].valid = 0U;
            m->buckets[(m->last_sec + k) % w].closed = 0U;
        }
    }
    m->last_sec = sec;
}

void drowsy_frame(drowsy_monitor_t *m, uint64_t at_ms, bool face, bool usable, bool closed)
{
    const uint64_t sec = at_ms / 1000U;
    if (sec < m->last_sec) return; /* out of order */
    if (face) {
        if (at_ms >= m->last_face_ms && at_ms - m->last_face_ms >= m->config.rest_ms) {
            /* the driver was away long enough to have rested: a new trip */
            m->rests++;
            clear_stats(m, at_ms);
        }
        if (at_ms > m->last_face_ms) m->last_face_ms = at_ms;
    }
    advance(m, sec);
    if (!usable) return;
    drowsy_bucket_t *b = &m->buckets[sec % m->config.perclos_window_s];
    if (b->valid < UINT16_MAX) {
        b->valid++;
        if (closed) b->closed++;
    }
}

static void push(uint64_t *ring, uint32_t size, uint32_t *head, uint32_t *n, uint64_t t)
{
    ring[*head] = t;
    *head = (*head + 1U) % size;
    if (*n < size) (*n)++;
}

void drowsy_closure(drowsy_monitor_t *m, uint64_t start_ms, uint64_t end_ms)
{
    if (end_ms < start_ms || end_ms < m->start_ms) return;
    const uint64_t dur = end_ms - start_ms;
    if (dur >= m->config.microsleep_ms) {
        push(m->micro_end_ms, DROWSY_MAX_MICRO, &m->micro_head, &m->n_micro, end_ms);
    } else if (dur >= m->config.long_closure_ms) {
        push(m->long_end_ms, DROWSY_MAX_LONG, &m->long_head, &m->n_long, end_ms);
    }
}

void drowsy_eye_closed(drowsy_monitor_t *m, uint64_t at_ms, bool counts)
{
    m->closure_open = true;
    m->closure_counts = counts;
    m->closure_start_ms = at_ms;
}

void drowsy_eye_opened(drowsy_monitor_t *m, uint64_t at_ms, bool discard)
{
    if (!m->closure_open) return;
    m->closure_open = false;
    if (m->closure_counts && !discard) drowsy_closure(m, m->closure_start_ms, at_ms);
}

void drowsy_eye_uncount(drowsy_monitor_t *m)
{
    m->closure_counts = false;
}

void drowsy_yawn(drowsy_monitor_t *m, uint64_t at_ms)
{
    if (at_ms < m->start_ms) return;
    push(m->yawn_ms, DROWSY_MAX_YAWN, &m->yawn_head, &m->n_yawn, at_ms);
}

static uint32_t count_recent(const uint64_t *ring, uint32_t n, uint64_t now_ms, uint32_t window_ms)
{
    uint32_t c = 0U;
    for (uint32_t i = 0U; i < n; i++) {
        if (ring[i] <= now_ms && now_ms - ring[i] < window_ms) c++;
    }
    return c;
}

static float maxf(float a, float b)
{
    return a > b ? a : b;
}

drowsy_advice_t drowsy_update(drowsy_monitor_t *m, uint64_t now_ms, bool can_cue)
{
    const drowsy_config_t *c = &m->config;
    drowsy_advice_t a = {0, 0U, DROWSY_CUE_NONE, -1.0f, 0.0f, 0U, 0U, 0U, 0U};
    if (now_ms < m->start_ms) return a;
    advance(m, now_ms / 1000U);
    /* PERCLOS over the full window, once the trip is that old and enough seconds had usable frames */
    uint32_t secs = 0U, valid = 0U, closed = 0U;
    for (uint32_t i = 0U; i < c->perclos_window_s; i++) {
        if (m->buckets[i].valid > 0U) secs++;
        valid += m->buckets[i].valid;
        closed += m->buckets[i].closed;
    }
    a.coverage = (float)secs / (float)c->perclos_window_s;
    const bool full = now_ms >= m->perclos_ms && now_ms - m->perclos_ms >= (uint64_t)c->perclos_window_s * 1000U;
    if (full && a.coverage >= c->min_coverage && valid > 0U) {
        a.perclos = (float)closed / (float)valid;
        if (!m->base_valid && now_ms - m->start_ms <= DROWSY_BASE_DEADLINE_MS) {
            m->base_valid = true;
            m->base_perclos = a.perclos;
            m->perclos_off = a.perclos > c->perclos_max_base;
        }
    }
    /* a late window says nothing about the start of the trip: then only the absolute thresholds apply */
    const bool use_perclos = m->base_valid ? !m->perclos_off : now_ms - m->start_ms > DROWSY_BASE_DEADLINE_MS;
    const float base = m->base_valid ? m->base_perclos : 0.0f;
    if (a.perclos >= 0.0f && use_perclos) {
        if (a.perclos >= maxf(c->perclos_l2, base + c->perclos_l2_delta)) {
            a.reasons |= DROWSY_R_PERCLOS1 | DROWSY_R_PERCLOS2;
        } else if (a.perclos >= maxf(c->perclos_l1, base + c->perclos_l1_delta)) {
            a.reasons |= DROWSY_R_PERCLOS1;
        }
    }
    a.long_count = count_recent(m->long_end_ms, m->n_long, now_ms, c->long_window_ms);
    a.micro_count = count_recent(m->micro_end_ms, m->n_micro, now_ms, c->micro_window_ms);
    if (a.long_count >= c->long_l1_count) a.reasons |= DROWSY_R_LONG;
    if (a.micro_count >= 1U) a.reasons |= DROWSY_R_MICRO1;
    if (a.micro_count >= c->micro_l2_count) a.reasons |= DROWSY_R_MICRO2;
    a.yawn_count = count_recent(m->yawn_ms, m->n_yawn, now_ms, c->yawn_window_ms);
    if (a.yawn_count >= c->yawn_l1_count) a.reasons |= DROWSY_R_YAWN;
    a.drive_ms = now_ms - m->start_ms;
    if (a.drive_ms >= c->drive_break_ms) a.reasons |= DROWSY_R_DRIVE;
    if (a.reasons & (DROWSY_R_PERCLOS2 | DROWSY_R_MICRO2)) {
        a.level = 2;
        m->latched_l2 = true;
    } else if (a.reasons & (DROWSY_R_PERCLOS1 | DROWSY_R_LONG | DROWSY_R_MICRO1 | DROWSY_R_DRIVE | DROWSY_R_YAWN)) {
        a.level = 1;
    }
    if (m->latched_l2 && a.level < 1) {
        a.level = 1; /* not fit to drive stays at least "signs of drowsiness" until a rest */
        a.reasons |= DROWSY_R_LATCH;
    }
    m->level = a.level;
    /* cue: on a rise at once (level 1 not sooner than DROWSY_MIN_GAP_MS after the last cue), then repeated */
    if (a.level == 0) {
        if (m->last_cue_level > 0) m->last_cue_level = 0;
        return a;
    }
    if (now_ms > m->last_face_ms && now_ms - m->last_face_ms > DROWSY_FACE_PRESENT_MS) return a; /* nobody to tell */
    if (!can_cue) return a; /* the speaker is busy: a due cue waits */
    const uint64_t since = now_ms >= m->last_cue_ms ? now_ms - m->last_cue_ms : 0U;
    bool due;
    if (a.level > m->last_cue_level) {
        due = a.level == 2 || m->last_cue_level < 0 || since >= DROWSY_MIN_GAP_MS;
    } else {
        due = since >= (a.level == 2 ? c->l2_repeat_ms : c->l1_repeat_ms);
    }
    if (due) {
        /* the message names the reason when it is only driving time, or only yawning (plus time) */
        const uint32_t eyes = a.reasons & ~(DROWSY_R_DRIVE | DROWSY_R_YAWN);
        if (a.level == 2) {
            a.cue = DROWSY_CUE_L2;
        } else if (eyes == 0U && (a.reasons & DROWSY_R_YAWN)) {
            a.cue = DROWSY_CUE_YAWN;
        } else if (eyes == 0U && a.reasons == DROWSY_R_DRIVE) {
            a.cue = DROWSY_CUE_BREAK;
        } else {
            a.cue = DROWSY_CUE_L1;
        }
        m->last_cue_ms = now_ms;
        m->last_cue_level = a.level;
    }
    return a;
}

const char *drowsy_cue_name(drowsy_cue_t cue)
{
    switch (cue) {
    case DROWSY_CUE_NONE: return "NONE";
    case DROWSY_CUE_L1: return "L1";
    case DROWSY_CUE_L2: return "L2";
    case DROWSY_CUE_BREAK: return "BREAK";
    case DROWSY_CUE_YAWN: return "YAWN";
    default: return "UNKNOWN";
    }
}
