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
