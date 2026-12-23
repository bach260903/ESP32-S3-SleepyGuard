/* Feature 008, D-027: see include/view_frame.h. */
#include "view_frame.h"

#include <stddef.h>

#define VIEW_MIN_MOVE_PX 8.0f /* wide px: a smaller correction is not worth the dropped pictures */
#define VIEW_MAX_MISSES 2U
#define VIEW_FORGET_MS 2000U /* no face this long: the next one is a new one (EYE_FACE_LOST_MS) */
#define VIEW_CLOSE_HYST 1.15f /* a near view is left only when the face is clearly close enough without it */

static const view_t WIDE = {0.0f, 0.0f, 1.0f};

static float absf(float v)
{
    return v < 0.0f ? -v : v;
}

static float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

float view_wide_x(const view_t *v, float x)
{
    return v->x0 + x / v->zoom;
}

float view_wide_y(const view_t *v, float y)
{
    return v->y0 + y / v->zoom;
}

float view_wide_len(const view_t *v, float len)
{
    return len / v->zoom;
}

bool view_config_valid(const view_config_t *c)
{
    if (c == NULL) return false;
    if (!(c->width > 0.0f && c->height > 0.0f)) return false;
    if (!(c->zoom > 1.0f && c->zoom <= 3.0f)) return false;
    if (!(c->max_eye_dist > 0.0f && c->edge_side > 0.0f && c->edge_up > 0.0f && c->edge_down > 0.0f)) return false;
    if (!(c->steady > 0.0f)) return false;
    /* the largest face that is enlarged must fit between the edges, else the view would never come to rest */
    const float d = c->max_eye_dist * VIEW_CLOSE_HYST;
    if (2.0f * c->edge_side * d >= c->width / c->zoom) return false;
    if ((c->edge_up + c->edge_down) * d >= c->height / c->zoom) return false;
    if (!(c->home_dist > 0.0f)) return false;
    return c->settle_ms > 0U && c->edge_ms > 0U && c->lost_ms > 0U && c->rest_ms > c->lost_ms && c->gap_ms > 0U &&
           c->gap_ms < c->settle_ms && c->judge_ms > c->settle_ms && c->recheck_ms > c->judge_ms;
}

static void set_view(view_state_t *s, view_t v, uint64_t at_ms)
{
    s->view = v;
    s->set_ms = at_ms;
    s->face_ms = at_ms;
    s->seen = false;
    s->steady = false;
    s->waiting = false;
    s->near_ms = at_ms;
    s->edge = false;
    if (s->moves < UINT32_MAX) s->moves++;
}

void view_init(view_state_t *s, const view_config_t *config, uint64_t now_ms)
{
    s->config = *config;
    s->last_ms = now_ms;
    set_view(s, WIDE, now_ms);
    s->home = false;
    s->home_x = s->home_y = s->home_d = 0.0f;
    s->wait_ms = now_ms;
    s->steady_ms = now_ms;
    s->steady_x = 0.0f;
    s->steady_y = 0.0f;
    s->edge_since_ms = now_ms;
    s->misses = 0U;
    s->resting = false;
    s->rest_until_ms = now_ms;
    s->held = false;
    s->moves = 0U;
}

void view_set_home(view_state_t *s, bool known, float x, float y, float d)
{
    s->home = known && d > 0.0f;
    s->home_x = x;
    s->home_y = y;
    s->home_d = d;
}

void view_hold_wide(view_state_t *s, bool hold)
{
    s->held = hold;
}

/* somebody else's face: far from the driver's place, or much smaller */
static bool elsewhere(const view_state_t *s, float x, float y, float d)
{
    const float r = s->config.home_dist * s->home_d;
    return s->home && (absf(x - s->home_x) > r || absf(y - s->home_y) > r || d < 0.5f * s->home_d);
}

/* the near window for a face with its eyes at (x, y), d apart, in wide px; kept inside the field */
static view_t near_view(const view_config_t *c, float x, float y, float d)
{
    const float w = c->width / c->zoom, h = c->height / c->zoom;
    const view_t v = {clampf(x - 0.5f * w, 0.0f, c->width - w),
                      clampf(y + c->below_eyes * d - 0.5f * h, 0.0f, c->height - h), c->zoom};
    return v;
}

static view_step_t keep(const view_state_t *s, bool settled)
{
    const view_step_t r = {false, s->view, "none", settled};
    return r;
}

static view_step_t change(view_state_t *s, view_t v, const char *reason, bool settled, uint64_t at_ms)
{
    set_view(s, v, at_ms);
    const view_step_t r = {true, v, reason, settled};
    return r;
}

static view_step_t wide_step(view_state_t *s, bool face, float x, float y, float d, uint64_t at_ms)
{
    const view_config_t *c = &s->config;
    if (s->resting && at_ms >= s->rest_until_ms) {
        s->resting = false;
        s->misses = 0U;
    }
    /* close enough, somebody else, or the near view does not work here: the wide picture is judged as it is */
    if (s->resting) return keep(s, true);
    if (!face) {
        if (at_ms - s->face_ms > c->gap_ms) s->steady = false; /* one missed picture is no new face */
        if (at_ms - s->face_ms > VIEW_FORGET_MS) s->waiting = false;
        return keep(s, true);
    }
    s->face_ms = at_ms;
    if (d > c->max_eye_dist || elsewhere(s, x, y, d)) {
        s->steady = false;
        s->waiting = false;
        return keep(s, true);
    }
    /* its eyes are not judged while it waits for the near view, but it never waits long: the eyes of a face that
     * does not come to rest are read as they are */
    if (!s->waiting || s->held) {
        s->waiting = true;
        s->wait_ms = at_ms;
    }
    const bool judge = s->held || at_ms - s->wait_ms >= c->judge_ms;
    if (!s->steady || absf(x - s->steady_x) > c->steady * d || absf(y - s->steady_y) > c->steady * d) {
        s->steady = true;
        s->steady_ms = at_ms;
        s->steady_x = x;
        s->steady_y = y;
        return keep(s, judge);
    }
    if (s->held || at_ms - s->steady_ms < c->settle_ms) return keep(s, judge);
    return change(s, near_view(c, x, y, d), "near", judge, at_ms);
}

static view_step_t near_step(view_state_t *s, bool face, float x, float y, float d, uint64_t at_ms)
{
    const view_config_t *c = &s->config;
    if (s->held) return change(s, WIDE, "hold", true, at_ms);
    if (!face) {
        s->edge = false;
        if (at_ms - s->face_ms < c->lost_ms) return keep(s, true);
        if (!s->seen && ++s->misses >= VIEW_MAX_MISSES) {
            s->resting = true;
            s->rest_until_ms = at_ms + c->rest_ms;
        }
        return change(s, WIDE, "lost", true, at_ms);
    }
    s->seen = true;
    s->misses = 0U;
    s->face_ms = at_ms;
    if (d > c->max_eye_dist * VIEW_CLOSE_HYST) return change(s, WIDE, "close", true, at_ms);
    if (elsewhere(s, x, y, d)) return change(s, WIDE, "home", true, at_ms);
    if (!s->home && at_ms - s->near_ms >= c->recheck_ms) return change(s, WIDE, "recheck", true, at_ms);
    const float w = c->width / c->zoom, h = c->height / c->zoom;
    const bool at_edge = x - s->view.x0 < c->edge_side * d || s->view.x0 + w - x < c->edge_side * d ||
                         y - s->view.y0 < c->edge_up * d || s->view.y0 + h - y < c->edge_down * d;
    if (!at_edge) {
        s->edge = false;
        return keep(s, true);
    }
    if (!s->edge) {
        s->edge = true;
        s->edge_since_ms = at_ms;
        return keep(s, true);
    }
    if (at_ms - s->edge_since_ms < c->edge_ms) return keep(s, true);
    const view_t v = near_view(c, x, y, d);
    if (absf(v.x0 - s->view.x0) < VIEW_MIN_MOVE_PX && absf(v.y0 - s->view.y0) < VIEW_MIN_MOVE_PX) {
        return keep(s, true); /* the edge of the field itself: nothing to gain */
    }
    const uint64_t near_ms = s->near_ms;
    view_step_t r = change(s, v, "edge", true, at_ms);
    s->near_ms = near_ms; /* following a face does not put the recheck off */
    s->seen = true; /* the face was there: a loss after this is no failed near view */
    return r;
}

view_step_t view_update(view_state_t *s, bool face, float eye_cx, float eye_cy, float eye_dist, uint64_t at_ms)
{
    if (at_ms < s->last_ms) return keep(s, false);
    s->last_ms = at_ms;
    const bool ok = face && eye_dist > 0.0f;
    const float x = view_wide_x(&s->view, eye_cx), y = view_wide_y(&s->view, eye_cy);
    const float d = view_wide_len(&s->view, eye_dist);
    return s->view.zoom > 1.0f ? near_step(s, ok, x, y, d, at_ms) : wide_step(s, ok, x, y, d, at_ms);
}
