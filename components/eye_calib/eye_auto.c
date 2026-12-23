/* Feature 011, D-034: automatic start and running threshold. See include/eye_auto.h. */
#include "eye_auto.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#define AUTO_MIN_HYST 0.02f
#define AUTO_STEP_MS 200U      /* one frame stands for at most this long */
#define AUTO_ABSENT_MS 5000U   /* nobody readable for this long: whoever comes next starts a new wait */
#define AUTO_SAME_SIZE 1.35f   /* as in posture_gate */
#define AUTO_MIN_SPAN 0.15f    /* closed eyes read at least this much above the open ones, whatever was measured */
#define AUTO_MEASURED_MS 20000.0f /* a guided calibration counts like this long */

bool eye_auto_config_valid(const eye_auto_config_t *k)
{
    if (k == NULL) return false;
    if (k->gap_ms >= k->steady_ms || k->wait_ms <= k->steady_ms || k->tau_ms < AUTO_STEP_MS) return false;
    if (!(k->same > 0.0f && k->start_max > 0.0f && k->start_max <= 1.0f)) return false;
    if (!(k->quantile > 0.0f && k->quantile < 1.0f && k->closed_weight > 0.0f && k->closed_weight <= 1.0f)) return false;
    if (!(k->closed_level > 0.0f && k->closed_level <= 1.0f && k->at > 0.0f && k->at < 1.0f)) return false;
    if (!(k->sure_at >= 0.0f && k->sure_at < 1.0f)) return false;
    if (!(k->thr_min > 0.0f && k->thr_min < k->thr_max && k->thr_max < 1.0f)) return false;
    return k->max_hyst >= AUTO_MIN_HYST && k->max_hyst < k->thr_min;
}

static void set_levels(eye_auto_t *a)
{
    const eye_auto_config_t *k = &a->config;
    const float span = k->closed_level - a->level;
    float thr = a->level + k->at * (span > AUTO_MIN_SPAN ? span : AUTO_MIN_SPAN);
    thr = thr < k->thr_min ? k->thr_min : (thr > k->thr_max ? k->thr_max : thr);
    const float half = 0.5f * (thr - a->level);
    a->thr = thr;
    a->sure = k->closed_level > thr ? thr + k->sure_at * (k->closed_level - thr) : thr;
    a->hyst = half >= k->max_hyst ? k->max_hyst : (half > AUTO_MIN_HYST ? half : AUTO_MIN_HYST);
}

void eye_auto_init(eye_auto_t *a, const eye_auto_config_t *config, uint64_t now_ms)
{
    memset(a, 0, sizeof *a);
    a->config = *config;
    a->last_ms = now_ms;
    set_levels(a);
}

static unsigned bin_of(float p)
{
    const int b = (int)(p * (float)EYE_AUTO_BINS);
    return b < 0 ? 0U : (b >= (int)EYE_AUTO_BINS ? EYE_AUTO_BINS - 1U : (unsigned)b);
}

static void learn_level(eye_auto_t *a, float p, bool closure, uint64_t at_ms)
{
    const eye_auto_config_t *k = &a->config;
    const uint64_t dt = a->any ? at_ms - a->last_ms : AUTO_STEP_MS;
    const float step = (float)(dt < AUTO_STEP_MS ? dt : AUTO_STEP_MS);
    a->any = true;
    a->last_ms = at_ms;
    const float keep = expf(-step / (float)k->tau_ms), add = closure ? step * k->closed_weight : step;
    a->total = 0.0f;
    a->w[bin_of(p)] += add / keep;
    for (unsigned i = 0; i < EYE_AUTO_BINS; i++) {
        a->w[i] *= keep;
        a->total += a->w[i];
    }
    if (a->total <= 0.0f) return;
    /* the value that `quantile` of the weight does not exceed, on a straight line inside its bin */
    float left = k->quantile * a->total;
    unsigned i = 0;
    while (i + 1U < EYE_AUTO_BINS && left > a->w[i]) left -= a->w[i++];
    const float in = a->w[i] > 0.0f ? left / a->w[i] : 0.0f;
    a->level = ((float)i + (in < 1.0f ? in : 1.0f)) / (float)EYE_AUTO_BINS;
    set_levels(a);
}

/* true while the face stays in one place */
static bool keep_posture(eye_auto_t *a, const posture_t *p, float eyes, uint64_t at_ms)
{
    const eye_auto_config_t *k = &a->config;
    posture_t *m = &a->mean;
    if (!a->run || at_ms - a->seen_ms > k->gap_ms || fabsf(p->cx - m->cx) > k->same * m->d ||
        fabsf(p->cy - m->cy) > k->same * m->d || p->d > AUTO_SAME_SIZE * m->d || m->d > AUTO_SAME_SIZE * p->d) {
        a->run = true;
        a->run_ms = at_ms;
        a->n = 0U;
        a->p_sum = 0.0f;
        *m = *p;
    }
    a->n++;
    a->p_sum += eyes;
    const float w = 1.0f / (float)a->n;
    m->d += w * (p->d - m->d);
    m->cx += w * (p->cx - m->cx);
    m->cy += w * (p->cy - m->cy);
    m->pitch += w * (p->pitch - m->pitch);
    m->roll_deg += w * (p->roll_deg - m->roll_deg);
    m->yaw += w * (p->yaw - m->yaw);
    if (at_ms - a->run_ms < k->steady_ms) return false;
    if (a->p_sum < k->start_max * (float)a->n) return true;
    a->run = false; /* kept, but looking down or asleep: try again from here */
    return false;
}

eye_auto_event_t eye_auto_frame(eye_auto_t *a, const posture_t *pose, float p, bool closure, uint64_t at_ms)
{
    if (a == NULL || pose == NULL || at_ms < a->last_ms || pose->d <= 0.0f) return EYE_AUTO_NONE;
    learn_level(a, p, closure, at_ms);
    if (a->started && a->posture.valid) return EYE_AUTO_NONE;
    if (!a->present || at_ms - a->seen_ms > AUTO_ABSENT_MS) {
        a->present = true;
        a->first_ms = at_ms;
        a->run = false;
    }
    const bool kept = keep_posture(a, pose, p, at_ms);
    a->seen_ms = at_ms;
    if (kept) {
        a->posture.valid = true;
        a->posture.base = a->mean;
    } else if (a->started || at_ms - a->first_ms < a->config.wait_ms) {
        return EYE_AUTO_NONE;
    }
    if (a->started) return EYE_AUTO_POSTURE;
    a->started = true;
    return EYE_AUTO_START;
}

void eye_auto_measured(eye_auto_t *a, float open, float closed, bool have_posture, uint64_t at_ms)
{
    memset(a->w, 0, sizeof a->w);
    a->w[bin_of(open)] = a->total = AUTO_MEASURED_MS;
    a->level = open;
    a->config.closed_level = closed;
    a->any = true;
    a->last_ms = at_ms > a->last_ms ? at_ms : a->last_ms;
    a->started = true;
    a->posture.valid = have_posture;
    a->run = false;
    set_levels(a);
}
