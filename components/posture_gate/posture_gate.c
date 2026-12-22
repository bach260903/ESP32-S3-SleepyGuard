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
        scale < k->min_scale || scale > k->max_scale) {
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
#define POSTURE_SAME_SIZE 1.35f

bool posture_learn_config_valid(const posture_learn_config_t *k)
{
    if (k == NULL) return false;
    if (!(k->same > 0.0f && k->far_dist > k->same)) return false;
    if (!(k->min_open > 0.5f && k->min_open <= 1.0f)) return false;
    return k->keep_ms > 0U && k->gap_ms > 0U && k->gap_ms < k->keep_ms && k->far_ms > 0U;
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
    m->far_run = false;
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

static bool far_from_known(const posture_model_t *m, const posture_gate_config_t *g, float far_dist, const posture_t *p)
{
    for (uint32_t i = 0; i < POSTURE_KNOWN_MAX; i++) {
        const posture_t *o = &m->known[i].base;
        if (!m->known[i].valid) continue;
        if (fabsf(p->cx - o->cx) <= far_dist * o->d && fabsf(p->cy - o->cy) <= far_dist * o->d &&
            p->d >= g->min_scale * o->d) {
            return false;
        }
    }
    return true;
}

static bool same_posture(const posture_t *a, const posture_t *b, float same)
{
    return fabsf(a->cx - b->cx) <= same * b->d && fabsf(a->cy - b->cy) <= same * b->d &&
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
    if (at_ms - m->run_ms < k->keep_ms) return false;
    const bool kept_open = m->n >= POSTURE_RUN_MIN_N && (float)m->n_open >= k->min_open * (float)m->n;
    /* well inside a known posture there is nothing to learn */
    bool known = false;
    for (uint32_t i = 0; i < POSTURE_KNOWN_MAX; i++) {
        known = known || (m->known[i].valid && posture_classify(g, &m->known[i], &m->mean) == POSTURE_NORMAL &&
                          fabsf(m->mean.cy - m->known[i].base.cy) <= 0.5f * g->max_dy * m->known[i].base.d &&
                          fabsf(m->mean.cx - m->known[i].base.cx) <= 0.5f * g->max_dx * m->known[i].base.d);
    }
    m->run = false; /* the next frame starts a new watch */
    if (known || !kept_open) return false;
    add_known(m, k->same);
    return true;
}

posture_frame_t posture_model_frame(posture_model_t *m, const posture_gate_config_t *g, const posture_learn_config_t *k,
                                    const posture_t *p, bool readable, bool open, uint64_t at_ms)
{
    posture_frame_t r = {POSTURE_NORMAL, true, false};
    if (!m->known[0].valid || p->d <= 0.0f) return r;
    if (far_from_known(m, g, k->far_dist, p)) {
        if (!m->far_run) {
            m->far_run = true;
            m->far_since_ms = at_ms;
        }
        if (at_ms - m->far_since_ms < k->far_ms) {
            r.cls = POSTURE_AWAY;
            r.use_eyes = false;
        } /* else nobody at the known places for a while: judge what is there */
        return r;
    }
    m->far_run = false;
    r.cls = classify_known(m, g, p);
    r.learned = readable && learn(m, g, k, p, open, at_ms);
    if (r.learned) r.cls = classify_known(m, g, p);
    return r;
}
