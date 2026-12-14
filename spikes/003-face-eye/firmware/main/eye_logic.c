// Pure eye-state logic. ASCII only. See eye_logic.h.
#include "eye_logic.h"

#include <math.h>
#include <string.h>

void eye_calib_reset(eye_calib_t *c)
{
    memset(c, 0, sizeof(*c));
}

static void stat_add(eye_stat_t *s, double x)
{
    s->n += 1.0;
    const double d = x - s->mean;
    s->mean += d / s->n;
    s->m2 += d * (x - s->mean);
}

float eye_stat_sd(const eye_stat_t *s)
{
    return s->n > 1.0 ? (float)sqrt(s->m2 / (s->n - 1.0)) : 0.0f;
}

void eye_calib_add(eye_calib_t *c, int closed, const float f[EYE_FEAT_COUNT])
{
    for (int i = 0; i < EYE_FEAT_COUNT; i++) {
        stat_add(closed ? &c->closed[i] : &c->open[i], (double)f[i]);
    }
}

int eye_calib_pick(const eye_calib_t *c, int min_samples, float hyst_frac, eye_model_t *out)
{
    memset(out, 0, sizeof(*out));
    out->feat = -1;
    float best = -1.0f;
    for (int i = 0; i < EYE_FEAT_COUNT; i++) {
        const eye_stat_t *o = &c->open[i];
        const eye_stat_t *k = &c->closed[i];
        if (o->n < min_samples || k->n < min_samples) continue;
        const float gap = (float)fabs(o->mean - k->mean);
        const float spread = eye_stat_sd(o) + eye_stat_sd(k) + 1e-6f;
        const float sep = gap / spread;
        if (sep > best) {
            best = sep;
            out->feat = i;
            out->sep = sep;
            out->mu_open = (float)o->mean;
            out->mu_closed = (float)k->mean;
            out->thr = (float)(0.5 * (o->mean + k->mean));
            out->hyst = hyst_frac * gap;
            out->closed_below = k->mean < o->mean;
        }
    }
    out->ok = out->feat >= 0;
    return out->ok;
}

void drowsy_init(drowsy_t *d, const drowsy_params_t *p, const eye_model_t *m)
{
    memset(d, 0, sizeof(*d));
    d->p = *p;
    d->m = *m;
    d->state = DROWSY_NO_FACE;
}

static int classify(const drowsy_t *d, float v)
{
    const eye_model_t *m = &d->m;
    if (!d->eye_closed) {
        return m->closed_below ? (v < m->thr - m->hyst) : (v > m->thr + m->hyst);
    }
    // currently closed: stay closed unless clearly open
    const int open = m->closed_below ? (v > m->thr + m->hyst) : (v < m->thr - m->hyst);
    return !open;
}

static void perclos_add(drowsy_t *d, uint32_t now_ms, uint32_t dt, int closed)
{
    if (now_ms - d->bucket_start >= 1000u) {
        uint32_t steps = (now_ms - d->bucket_start) / 1000u;
        if (steps > DROWSY_PERCLOS_BUCKETS) steps = DROWSY_PERCLOS_BUCKETS;
        for (uint32_t i = 0; i < steps; i++) {
            d->bucket_idx = (d->bucket_idx + 1) % DROWSY_PERCLOS_BUCKETS;
            d->closed_acc[d->bucket_idx] = 0;
            d->total_acc[d->bucket_idx] = 0;
        }
        d->bucket_start = now_ms - ((now_ms - d->bucket_start) % 1000u);
    }
    d->total_acc[d->bucket_idx] += dt;
    if (closed) d->closed_acc[d->bucket_idx] += dt;
}

drowsy_state_t drowsy_update(drowsy_t *d, uint32_t now_ms, int face_ok, float value)
{
    uint32_t dt = 0;
    if (!d->have_update) {
        d->have_update = 1;
        d->bucket_start = now_ms;
    } else {
        dt = now_ms - d->last_update;
        if (dt > 500u) dt = 500u;
    }
    d->last_update = now_ms;

    if (face_ok) {
        d->have_face = 1;
        d->last_face = now_ms;
        const int closed = classify(d, value);
        if (closed && !d->eye_closed) {
            d->have_closed_since = 1;
            d->closed_since = now_ms;
            d->have_open_since = 0;
        } else if (!closed && (d->eye_closed || !d->have_open_since)) {
            d->have_open_since = 1;
            d->open_since = now_ms;
            d->have_closed_since = 0;
        }
        d->eye_closed = closed;
        perclos_add(d, now_ms, dt, closed);
    }

    const uint32_t lost = d->have_face ? now_ms - d->last_face : 0xffffffffu;
    if (!face_ok && lost > d->p.face_grace_ms) {
        // real face loss: forget the eye state
        d->eye_closed = 0;
        d->have_closed_since = 0;
        d->have_open_since = 0;
    }

    const uint32_t closed_ms = drowsy_closed_ms(d, now_ms);
    const int reopened = d->have_open_since && !d->eye_closed && (now_ms - d->open_since) >= d->p.reopen_ms;

    drowsy_state_t s;
    if (!face_ok && lost > d->p.no_face_ms) {
        s = DROWSY_NO_FACE;
    } else if (d->eye_closed && closed_ms >= d->p.alarm_ms) {
        s = DROWSY_ALARM;
    } else if (d->state == DROWSY_ALARM && !reopened && (face_ok || lost <= d->p.face_grace_ms)) {
        s = DROWSY_ALARM; // hysteresis: eyes must stay open reopen_ms before leaving
    } else if (d->eye_closed && closed_ms >= d->p.suspect_ms) {
        s = DROWSY_SUSPECT;
    } else if (!face_ok && d->state == DROWSY_NO_FACE) {
        s = DROWSY_NO_FACE;
    } else if (d->p.perclos_warn > 0.0f && drowsy_perclos_cover_ms(d) >= d->p.perclos_min_ms &&
               drowsy_perclos(d) >= d->p.perclos_warn - (d->state == DROWSY_WARN ? 0.03f : 0.0f)) {
        s = DROWSY_WARN;
    } else {
        s = DROWSY_AWAKE;
    }
    d->state = s;
    return s;
}

uint32_t drowsy_closed_ms(const drowsy_t *d, uint32_t now_ms)
{
    return (d->eye_closed && d->have_closed_since) ? now_ms - d->closed_since : 0u;
}

float drowsy_perclos(const drowsy_t *d)
{
    uint32_t c = 0, t = 0;
    for (int i = 0; i < DROWSY_PERCLOS_BUCKETS; i++) {
        c += d->closed_acc[i];
        t += d->total_acc[i];
    }
    return t ? (float)c / (float)t : 0.0f;
}

uint32_t drowsy_perclos_cover_ms(const drowsy_t *d)
{
    uint32_t t = 0;
    for (int i = 0; i < DROWSY_PERCLOS_BUCKETS; i++) t += d->total_acc[i];
    return t;
}

const char *drowsy_state_name(drowsy_state_t s)
{
    switch (s) {
    case DROWSY_AWAKE: return "AWAKE";
    case DROWSY_WARN: return "WARN";
    case DROWSY_SUSPECT: return "SUSPECT";
    case DROWSY_ALARM: return "ALARM";
    default: return "NO_FACE";
    }
}

const char *eye_feat_name(int f)
{
    switch (f) {
    case EYE_FEAT_STD: return "std";
    case EYE_FEAT_VGRAD: return "vgrad";
    case EYE_FEAT_DARK: return "dark";
    case EYE_FEAT_STD_R: return "std_r";
    case EYE_FEAT_VGRAD_R: return "vgrad_r";
    case EYE_FEAT_DARK_R: return "dark_r";
    case EYE_FEAT_CNN: return "cnn";
    default: return "none";
    }
}
