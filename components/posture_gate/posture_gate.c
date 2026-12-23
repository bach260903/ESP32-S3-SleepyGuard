/* Feature 004, D-020: posture relative to the calibration. See include/posture_gate.h. */
#include "posture_gate.h"

#include <math.h>
#include <stddef.h>

#define POSTURE_MAX_SAMPLES 160U
#define POSTURE_MIN_BASE_PITCH 0.05f /* below this the base pitch is not usable for a ratio */

bool posture_gate_config_valid(const posture_gate_config_t *k)
{
    if (k == NULL) return false;
    if (!(k->max_dy > 0.0f && k->max_dx > 0.0f)) return false;
    if (!(k->min_scale > 0.0f && k->min_scale < 1.0f && k->max_scale > 1.0f)) return false;
    if (!(k->tip_pitch_ratio > 0.0f && k->tip_pitch_ratio < 1.0f)) return false;
    if (!(k->max_yaw > 0.0f)) return false;
    return k->tilt_roll_deg > 0.0f;
}

/* median of n values (0 < n <= POSTURE_MAX_SAMPLES), insertion sort of a copy */
static float median_of(const posture_t *s, uint32_t n, size_t offset)
{
    float v[POSTURE_MAX_SAMPLES];
    for (uint32_t i = 0; i < n; i++) {
        const float x = *(const float *)((const char *)&s[i] + offset);
        uint32_t j = i;
        while (j > 0U && v[j - 1U] > x) {
            v[j] = v[j - 1U];
            j--;
        }
        v[j] = x;
    }
    return (n % 2U) ? v[n / 2U] : 0.5f * (v[n / 2U - 1U] + v[n / 2U]);
}

bool posture_baseline_from(const posture_t *samples, uint32_t n, posture_baseline_t *out)
{
    out->valid = false;
    if (samples == NULL || n == 0U) return false;
    if (n > POSTURE_MAX_SAMPLES) n = POSTURE_MAX_SAMPLES;
    out->base.d = median_of(samples, n, offsetof(posture_t, d));
    out->base.cx = median_of(samples, n, offsetof(posture_t, cx));
    out->base.cy = median_of(samples, n, offsetof(posture_t, cy));
    out->base.pitch = median_of(samples, n, offsetof(posture_t, pitch));
    out->base.roll_deg = median_of(samples, n, offsetof(posture_t, roll_deg));
    out->base.yaw = median_of(samples, n, offsetof(posture_t, yaw));
    out->valid = out->base.d > 0.0f;
    return out->valid;
}

posture_class_t posture_classify(const posture_gate_config_t *k, const posture_baseline_t *b, const posture_t *p)
{
    if (k == NULL || b == NULL || p == NULL || !b->valid || b->base.d <= 0.0f || p->d <= 0.0f) {
        return POSTURE_NORMAL;
    }
    const posture_t *o = &b->base;
    /* dozing signs first: they must never be gated away */
    if (o->pitch > POSTURE_MIN_BASE_PITCH && p->pitch / o->pitch < k->tip_pitch_ratio) {
        return POSTURE_NOD;
    }
    if (fabsf(p->roll_deg - o->roll_deg) > k->tilt_roll_deg) {
        return POSTURE_NOD;
    }
    const float scale = p->d / o->d;
    if (fabsf(p->cy - o->cy) / o->d > k->max_dy || fabsf(p->cx - o->cx) / o->d > k->max_dx ||
        scale < k->min_scale || scale > k->max_scale || fabsf(p->yaw - o->yaw) > k->max_yaw) {
        return POSTURE_AWAY;
    }
    return POSTURE_NORMAL;
}

const char *posture_class_name(posture_class_t cls)
{
    switch (cls) {
    case POSTURE_NORMAL: return "NORMAL";
    case POSTURE_AWAY: return "AWAY";
    case POSTURE_NOD: return "NOD";
    }
    return "UNKNOWN";
}

/* ---------------------------------------------------------------- D-028: the driving postures of a trip */
#define POSTURE_RUN_MAX_N 250U /* the mean follows slowly from here on */
#define POSTURE_RUN_MIN_N 40U  /* too few readable frames say nothing */
#define POSTURE_SAME_YAW 0.20f /* the head turned further than this from the mean: another posture */
#define POSTURE_SAME_SIZE 1.35f

bool posture_learn_config_valid(const posture_learn_config_t *k)
{
    if (k == NULL) return false;
    if (!(k->same > 0.0f && k->far_dist > k->same)) return false;
    if (!(k->min_open > 0.0f && k->min_open <= 1.0f)) return false;
    return k->keep_ms > 0U && k->gap_ms > 0U && k->gap_ms < k->keep_ms && k->far_ms > 0U && k->sounding_ms > 0U;
}

void posture_model_init(posture_model_t *m, const posture_baseline_t *calibrated)
{
    for (uint32_t i = 0; i < POSTURE_KNOWN_MAX; i++) {
        m->known[i].valid = false;
    }
    m->known[0] = *calibrated;
    m->next = 1U;
    m->learned = 0U;
    m->run = false;
    m->out = false;
    m->back = false;
    m->far_run = false;
    m->near_closed_ms = 0U;
    m->far_keep = false;
}

/* the class against every known posture: AWAY only when all of them say so */
static posture_class_t classify_known(const posture_model_t *m, const posture_gate_config_t *g, const posture_t *p)
{
    posture_class_t cls = POSTURE_AWAY;
    for (uint32_t i = 0; i < POSTURE_KNOWN_MAX; i++) {
        if (!m->known[i].valid) continue;
        const posture_class_t c = posture_classify(g, &m->known[i], p);
        if (c == POSTURE_NORMAL) return POSTURE_NORMAL;
        if (c == POSTURE_NOD) cls = POSTURE_NOD;
    }
    return cls;
}

/* size of a face against a known one. A head turned to the side has its eyes close together, but the nose is as far below
 * them as before: the larger of the two ratios counts (D-033) */
static float size_of(const posture_t *p, const posture_t *o)
{
    const float d = p->d / o->d, nose = p->pitch * p->d, nose0 = o->pitch * o->d;
    return o->pitch > POSTURE_MIN_BASE_PITCH && nose > d * nose0 ? nose / nose0 : d;
}

/* somebody else's face: well to the side of every known posture, or much smaller. Not judged by height: a driver
 * who falls asleep sinks straight down. The way to the side is measured in the larger of the two faces (D-034): the driver
 * who was first seen while sitting down, farther from the camera, is no stranger when he has moved up */
static bool far_from_known(const posture_model_t *m, const posture_gate_config_t *g, float far_dist, const posture_t *p)
{
    for (uint32_t i = 0; i < POSTURE_KNOWN_MAX; i++) {
        const posture_t *o = &m->known[i].base;
        if (!m->known[i].valid) continue;
        const float d = p->d > o->d ? p->d : o->d;
        if (fabsf(p->cx - o->cx) <= far_dist * d && size_of(p, o) >= g->min_scale) return false;
    }
    return true;
}

static bool same_posture(const posture_t *a, const posture_t *b, float same)
{
    return fabsf(a->cx - b->cx) <= same * b->d && fabsf(a->cy - b->cy) <= same * b->d &&
           fabsf(a->yaw - b->yaw) <= POSTURE_SAME_YAW &&
           a->d <= POSTURE_SAME_SIZE * b->d && b->d <= POSTURE_SAME_SIZE * a->d;
}

static void start_run(posture_model_t *m, const posture_t *p, uint64_t at_ms)
{
    m->run = true;
    m->mean = *p;
    m->run_ms = at_ms;
    m->in_ms = at_ms;
    m->n = 0U;
    m->n_open = 0U;
}

static void add_known(posture_model_t *m, float same)
{
    /* a learned posture that has drifted is replaced in its place, else the older one makes room */
    uint32_t slot = 0U;
    for (uint32_t i = 1U; i < POSTURE_KNOWN_MAX; i++) {
        if (m->known[i].valid && same_posture(&m->mean, &m->known[i].base, same)) slot = i;
    }
    if (slot == 0U) {
        slot = m->next;
        m->next = m->next + 1U < POSTURE_KNOWN_MAX ? m->next + 1U : 1U;
    }
    m->known[slot].valid = true;
    m->known[slot].base = m->mean;
    if (m->learned < UINT32_MAX) m->learned++;
}

/* true when the posture of this frame has just been kept long enough to become a driving posture */
static bool learn(posture_model_t *m, const posture_gate_config_t *g, const posture_learn_config_t *k, const posture_t *p,
                  bool open, uint64_t at_ms)
{
    if (!m->run) {
        start_run(m, p, at_ms);
    } else if (!same_posture(p, &m->mean, k->same)) {
        if (at_ms - m->in_ms < k->gap_ms) return false; /* a glance elsewhere */
        start_run(m, p, at_ms);
    }
    m->in_ms = at_ms;
    m->n++;
    m->n_open += open;
    const float w = 1.0f / (float)(m->n < POSTURE_RUN_MAX_N ? m->n : POSTURE_RUN_MAX_N);
    m->mean.d += w * (p->d - m->mean.d);
    m->mean.cx += w * (p->cx - m->mean.cx);
    m->mean.cy += w * (p->cy - m->mean.cy);
    m->mean.pitch += w * (p->pitch - m->mean.pitch);
    m->mean.roll_deg += w * (p->roll_deg - m->mean.roll_deg);
    m->mean.yaw += w * (p->yaw - m->mean.yaw);
    if (at_ms - m->run_ms < k->keep_ms) return false;
    const bool kept_open = m->n >= POSTURE_RUN_MIN_N && (float)m->n_open >= k->min_open * (float)m->n;
    /* well inside a known posture there is nothing to learn */
    bool known = false;
    for (uint32_t i = 0; i < POSTURE_KNOWN_MAX; i++) {
        known = known || (m->known[i].valid && posture_classify(g, &m->known[i], &m->mean) == POSTURE_NORMAL &&
                          fabsf(m->mean.cy - m->known[i].base.cy) <= 0.5f * g->max_dy * m->known[i].base.d &&
                          fabsf(m->mean.cx - m->known[i].base.cx) <= 0.5f * g->max_dx * m->known[i].base.d &&
                          fabsf(m->mean.yaw - m->known[i].base.yaw) <= 0.5f * g->max_yaw);
    }
    m->run = false; /* the next frame starts a new watch */
    if (known || !kept_open) return false;
    add_known(m, k->same);
    return true;
}

/* AWAY holds a closure back; for a driver whose eyes are open most of the time it must not do so for ever */
static posture_class_t limit_away(posture_model_t *m, const posture_learn_config_t *k, posture_class_t cls, bool readable,
                                  bool open, uint64_t at_ms)
{
    if (cls == POSTURE_AWAY) {
        m->back = false;
        if (!m->out) {
            m->out = true;
            m->out_ms = at_ms;
            m->out_open = open ? 1.0f : 0.0f;
            m->out_read_ms = at_ms;
        }
    } else if (m->out && cls == POSTURE_NORMAL) {
        if (!m->back) {
            m->back = true;
            m->back_ms = at_ms;
        }
        if (at_ms - m->back_ms >= k->gap_ms) m->out = false;
    }
    if (!m->out) return cls;
    const uint64_t since = at_ms - m->out_ms;
    if (readable && at_ms > m->out_read_ms) {
        /* the mean over the first keep_ms, then one that forgets; a gap counts as gap_ms at most */
        const uint64_t dt = at_ms - m->out_read_ms;
        const float w = (float)(dt < k->gap_ms ? dt : k->gap_ms) / (float)(since < k->keep_ms ? since : k->keep_ms);
        m->out_open += (w < 1.0f ? w : 1.0f) * ((open ? 1.0f : 0.0f) - m->out_open);
        m->out_read_ms = at_ms;
    }
    return cls == POSTURE_AWAY && since >= k->keep_ms && m->out_open >= k->min_open ? POSTURE_NORMAL : cls;
}

posture_frame_t posture_model_frame(posture_model_t *m, const posture_gate_config_t *g, const posture_learn_config_t *k,
                                    const posture_t *p, bool readable, bool open, uint32_t closed_ms, uint64_t at_ms)
{
    posture_frame_t r = {POSTURE_NORMAL, true, true, false};
    if (!m->known[0].valid || p->d <= 0.0f) return r;
    if (far_from_known(m, g, k->far_dist, p)) {
        if (!m->far_run) {
            m->far_run = true;
            m->far_since_ms = at_ms;
            m->far_keep = closed_ms > 0U && m->near_closed_ms >= k->sounding_ms;
        }
        if (at_ms - m->far_since_ms < k->far_ms) {
            r.cls = POSTURE_AWAY;
            r.face = m->far_keep;
            r.use_eyes = false;
        } /* else nobody at the known places for a while: judge what is there */
        return r;
    }
    m->far_run = false;
    m->near_closed_ms = closed_ms;
    r.cls = classify_known(m, g, p);
    r.learned = readable && learn(m, g, k, p, open, at_ms);
    if (r.learned) r.cls = classify_known(m, g, p);
    r.cls = limit_away(m, k, r.cls, readable, open, at_ms);
    return r;
}
