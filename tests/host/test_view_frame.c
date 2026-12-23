/* Feature 008 (D-027): host tests for components/view_frame (gcc -std=c11 -Wall -Wextra -Werror). A small
 * made-up world stands in for camera and face detector: a face somewhere in the field is found when it is
 * inside the picture; after each new view a few pictures are dropped, as the camera worker does. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "view_frame.h"

static int s_fail = 0;
#define CHECK(cond, msg)                                                   \
    do {                                                                   \
        if (!(cond)) {                                                     \
            printf("FAIL %s (line %d)\n", msg, __LINE__);                  \
            s_fail++;                                                      \
        }                                                                  \
    } while (0)

static const view_config_t CFG = {320.0f, 240.0f, 1.6f, 36.0f, 0.9f, 1.4f, 1.1f, 2.0f, 0.6f, 400U, 250U, 500U, 30000U,
                                  300U, 1500U, 2.5f, 15000U};

typedef struct {
    view_state_t s;
    uint64_t t;
    bool there;        /* somebody sits there */
    float x, y, d;     /* eyes in wide px */
    bool blind_near;   /* the detector fails on enlarged pictures */
    unsigned miss_every; /* the detector misses every n-th picture (0: none) */
    unsigned found_of_7; /* it finds the face in this many of 7 pictures, then misses the rest in a row (0: all) */
    bool other;        /* a second, smaller face (a passenger); the larger one in the picture is taken */
    float ox, oy, od;
    unsigned driver_seen;
    unsigned frames, found, judged, sets;
    uint64_t worst_gap, last_found;
    const char *last_reason;
    float view_d;      /* eye distance in the last picture with a face */
} world_t;

static void world(world_t *w, float x, float y, float d)
{
    memset(w, 0, sizeof *w);
    view_init(&w->s, &CFG, 0);
    w->there = true;
    w->x = x;
    w->y = y;
    w->d = d;
    w->last_reason = "none";
}

static bool inside(float px, float py, float pd)
{
    return px > pd && px < CFG.width - pd && py > 0.7f * pd && py < CFG.height - 1.5f * pd;
}

static void run(world_t *w, uint64_t ms)
{
    for (const uint64_t end = w->t + ms; w->t < end;) {
        const view_t v = w->s.view;
        float px = (w->x - v.x0) * v.zoom, py = (w->y - v.y0) * v.zoom, pd = w->d * v.zoom;
        bool face = w->there && inside(px, py, pd) && !(w->blind_near && v.zoom > 1.0f);
        w->driver_seen += face;
        if (!face && w->other) {
            px = (w->ox - v.x0) * v.zoom;
            py = (w->oy - v.y0) * v.zoom;
            pd = w->od * v.zoom;
            face = inside(px, py, pd);
        }
        if (w->miss_every && w->frames % w->miss_every == w->miss_every - 1U) face = false;
        if (w->found_of_7 && w->frames % 7U >= w->found_of_7) face = false;
        const view_step_t r = view_update(&w->s, face, px, py, pd, w->t);
        w->frames++;
        if (face) {
            w->found++;
            w->judged += r.settled;
            w->last_found = w->t;
            w->view_d = pd;
        } else if (w->t - w->last_found > w->worst_gap) {
            w->worst_gap = w->t - w->last_found;
        }
        w->t += face ? 60U : 170U; /* the detectors are slow while they search */
        if (r.set) {
            w->sets++;
            w->last_reason = r.reason;
            w->t += 150U; /* pictures dropped after a new view */
        }
    }
}

static bool near(const world_t *w) { return w->s.view.zoom > 1.0f; }

static bool in_field(const view_t *v)
{
    return v->x0 >= 0.0f && v->y0 >= 0.0f && v->x0 + CFG.width / v->zoom <= CFG.width + 0.01f &&
           v->y0 + CFG.height / v->zoom <= CFG.height + 0.01f;
}

int main(void)
{
    world_t w;
    view_config_t bad = CFG;
    CHECK(view_config_valid(&CFG) && !view_config_valid(NULL), "config valid");
    bad.zoom = 1.0f;
    CHECK(!view_config_valid(&bad), "zoom 1 is no near view");
    bad = CFG;
    bad.max_eye_dist = 60.0f;
    CHECK(!view_config_valid(&bad), "a face that does not fit between the edges");

    /* the driver of the bench runs: eyes at (165, 85), 27 px apart */
    world(&w, 165.0f, 85.0f, 27.0f);
    run(&w, 300);
    CHECK(!near(&w) && w.judged == 0U, "not before the face is steady, and its eyes are not judged yet");
    run(&w, 700);
    CHECK(near(&w) && w.sets == 1U && strcmp(w.last_reason, "near") == 0, "steady face: near view");
    CHECK(in_field(&w.s.view) && fabsf(w.view_d - 27.0f * 1.6f) < 0.01f, "the eyes are 43 px apart now");
    w.judged = w.found = 0U;
    run(&w, 5000);
    CHECK(w.sets == 1U && w.judged == w.found && w.found > 50U, "it stays and every picture is judged");
    /* positions come back in wide pixels */
    {
        const view_t v = w.s.view;
        const float px = (w.x - v.x0) * v.zoom, py = (w.y - v.y0) * v.zoom;
        CHECK(fabsf(view_wide_x(&v, px) - w.x) < 0.01f && fabsf(view_wide_y(&v, py) - w.y) < 0.01f &&
                  fabsf(view_wide_len(&v, 27.0f * v.zoom) - 27.0f) < 0.01f, "wide coordinates");
    }

    view_set_home(&w.s, true, 110.0f, 120.0f, 27.0f); /* the middle of the movements below */
    /* small movements, and looking down at a phone (0.9 eye distances down): no move */
    w.x += 12.0f;
    run(&w, 1000);
    w.x -= 20.0f;
    w.y += 0.9f * 27.0f;
    run(&w, 3000);
    CHECK(w.sets == 1U, "normal movements stay inside the near view");
    /* sliding further down: the view follows, the face is never lost for long */
    w.worst_gap = 0U;
    for (int i = 0; i < 20; i++) {
        w.y += 3.0f;
        run(&w, 100);
    }
    run(&w, 1500);
    CHECK(near(&w) && w.sets == 2U && strcmp(w.last_reason, "edge") == 0 && w.worst_gap == 0U,
          "the view follows a face that sinks, without losing it");
    /* the detector misses a few pictures: no reaction before lost_ms */
    w.there = false;
    run(&w, 300);
    w.there = true;
    run(&w, 1000);
    CHECK(near(&w) && w.sets == 2U, "a short miss does not change the view");
    /* a jump out of the view (slumping sideways): wide for a moment, found again within 2 s (EYE_FACE_LOST_MS) */
    w.worst_gap = 0U;
    w.x = 60.0f;
    w.y = 150.0f;
    run(&w, 3000);
    CHECK(near(&w) && w.worst_gap < 1500U, "found again after a jump");
    CHECK(in_field(&w.s.view), "the view stays inside the field");

    /* the seat is empty, then the driver is back somewhere else */
    w.there = false;
    run(&w, 5000);
    CHECK(!near(&w) && strcmp(w.last_reason, "lost") == 0 && !w.s.resting, "empty seat: wide");
    const unsigned sets = w.sets;
    run(&w, 60000);
    CHECK(w.sets == sets, "an empty seat gives no more changes");
    w.there = true;
    w.x = 200.0f;
    w.y = 60.0f;
    view_set_home(&w.s, false, 0.0f, 0.0f, 0.0f);
    run(&w, 2000);
    CHECK(near(&w), "back: near again");

    /* a face in the corner of the field: clamped, and no endless moves */
    world(&w, 30.0f, 20.0f, 27.0f);
    run(&w, 10000);
    CHECK(near(&w) && in_field(&w.s.view) && w.sets == 1U, "corner of the field: one view, no hunting");

    /* somebody close to the camera: the wide view has enough pixels */
    world(&w, 160.0f, 90.0f, 45.0f);
    run(&w, 5000);
    CHECK(!near(&w) && w.sets == 0U && w.judged == w.found, "close face: wide, judged from the first picture");
    w.d = 30.0f; /* leans back */
    run(&w, 2000);
    CHECK(near(&w), "leans back: near");
    w.d = 39.0f; /* a little closer: still near (hysteresis) */
    run(&w, 2000);
    CHECK(near(&w), "a little closer: no flapping");
    w.d = 48.0f;
    run(&w, 2000);
    CHECK(!near(&w) && strcmp(w.last_reason, "close") == 0, "close: wide again");

    /* the detector cannot cope with the enlarged picture: give up for a while and judge the wide one */
    world(&w, 165.0f, 85.0f, 27.0f);
    w.blind_near = true;
    run(&w, 6000);
    CHECK(!near(&w) && w.s.resting && w.sets == 4U, "two failed near views: stay wide");
    w.judged = w.found = 0U;
    run(&w, 20000);
    CHECK(w.found > 300U && w.judged == w.found, "and the eyes are judged there: the alarm never depends on the zoom");
    w.blind_near = false;
    run(&w, 15000);
    CHECK(near(&w), "tried again after 30 s");

    /* a weak detection: every 6th, 3rd or 2nd picture without a face (review of 2026-12-23: it never came to rest,
     * and the eyes were never judged) */
    for (unsigned n = 6; n >= 2; n = n == 6 ? 3 : n - 1) {
        world(&w, 165.0f, 85.0f, 27.0f);
        w.miss_every = n;
        run(&w, 3000);
        CHECK(near(&w), "missed pictures do not keep the near view away");
        w.judged = w.found = 0U;
        run(&w, 10000);
        CHECK(w.judged * 10U >= w.found * 9U && w.found > 20U, "missed pictures: the eyes are judged");
    }
    /* found in 5 to 2 pictures of 7, with gaps of up to 0.9 s: too weak for the near view, but the eyes are judged
     * (second review of 2026-12-23: the wait began again after every gap) */
    for (unsigned n = 5; n >= 2; n--) {
        world(&w, 165.0f, 85.0f, 27.0f);
        w.found_of_7 = n;
        run(&w, 6000);
        w.judged = w.found = 0U;
        run(&w, 20000);
        CHECK(w.judged * 10U >= w.found * 9U && w.found > 20U, "long gaps: the eyes are judged");
    }
    /* a head that never keeps still (more than 0.6 eye distances every 200 ms) */
    world(&w, 165.0f, 85.0f, 27.0f);
    w.found = w.judged = 0U;
    for (int i = 0; i < 100; i++) {
        w.x = i % 2 ? 150.0f : 185.0f;
        run(&w, 200);
    }
    CHECK(w.judged * 10U >= w.found * 9U, "a restless head is judged in the whole field after 1.5 s");

    /* a passenger: once the driver's place is known the near view is only for the driver */
    world(&w, 165.0f, 85.0f, 27.0f);
    w.other = true;
    w.ox = 270.0f;
    w.oy = 100.0f;
    w.od = 18.0f;
    run(&w, 3000);
    CHECK(near(&w) && w.driver_seen > 0U, "the driver, enlarged");
    view_set_home(&w.s, true, 165.0f, 85.0f, 27.0f);
    w.there = false; /* turns away for 3 s */
    run(&w, 3000);
    CHECK(!near(&w), "only the passenger is left: whole field, not a window around him");
    w.there = true;
    w.driver_seen = 0U;
    run(&w, 1500);
    CHECK(w.driver_seen > 10U && near(&w), "the driver is found again at once");
    /* the same before the calibration: the whole field is looked at again now and then */
    world(&w, 70.0f, 85.0f, 27.0f); /* outside the window around the passenger */
    w.other = true;
    w.ox = 270.0f;
    w.oy = 100.0f;
    w.od = 18.0f;
    w.there = false;
    run(&w, 5000);
    CHECK(near(&w), "nobody else there yet: the passenger is enlarged");
    w.there = true;
    run(&w, 16000);
    CHECK(w.driver_seen > 0U && near(&w) && fabsf(w.view_d - 27.0f * 1.6f) < 0.1f, "the driver is found within 15 s");
    w.other = false;
    view_set_home(&w.s, true, 70.0f, 85.0f, 27.0f);
    const unsigned sets_home = w.sets;
    run(&w, 60000);
    CHECK(w.sets == sets_home, "place known: no more looking around");
    for (int i = 0; i < 40; i++) { /* leans far over, slowly: the window follows only so far */
        w.x += 3.0f;
        run(&w, 200);
    }
    CHECK(!near(&w) && w.worst_gap < 1000U, "far from the driver's place: whole field");

    /* the wait for the near view starts again with each new face */
    world(&w, 165.0f, 85.0f, 27.0f);
    run(&w, 300);
    w.there = false;
    run(&w, 3000);
    w.there = true;
    w.judged = 0U;
    run(&w, 300);
    CHECK(w.judged == 0U && !near(&w), "not judged by the time the last one had waited");

    /* somebody walks past: a face that keeps moving is not chased */
    world(&w, 20.0f, 90.0f, 25.0f);
    for (int i = 0; i < 40; i++) {
        w.x += 7.0f;
        run(&w, 60);
    }
    CHECK(w.sets == 0U, "a moving face is not enlarged");

    /* bench: the whole field is kept while held, its eyes are judged as they are; then the near view comes at once */
    world(&w, 165.0f, 85.0f, 27.0f);
    view_hold_wide(&w.s, true);
    run(&w, 10000);
    CHECK(w.sets == 0U && w.found > 100U && w.judged == w.found, "held: whole field, every picture judged");
    view_hold_wide(&w.s, false);
    run(&w, 60);
    CHECK(near(&w) && w.sets == 1U, "let go: a steady face is enlarged with the next picture");
    run(&w, 2000);
    view_hold_wide(&w.s, true);
    run(&w, 60);
    CHECK(!near(&w) && strcmp(w.last_reason, "hold") == 0, "held again: whole field with the next picture");
    w.judged = w.found = 0U;
    run(&w, 1500);
    CHECK(!near(&w) && w.found > 10U && w.judged == w.found, "and it is judged");
    view_hold_wide(&w.s, false);
    run(&w, 60);
    CHECK(near(&w), "enlarged at once again");
    world(&w, 165.0f, 85.0f, 27.0f); /* let go while the head is moving: not judged at first, as without the bench */
    view_hold_wide(&w.s, true);
    for (int i = 0; i < 60; i++) {
        w.x += i % 2 ? 20.0f : -20.0f;
        run(&w, 60);
    }
    view_hold_wide(&w.s, false);
    w.judged = 0U;
    for (int i = 0; i < 16; i++) {
        w.x += i % 2 ? 20.0f : -20.0f;
        run(&w, 60);
    }
    CHECK(!near(&w) && w.judged == 0U, "let go while moving: waits for the near view");

    /* time going backwards changes nothing */
    world(&w, 165.0f, 85.0f, 27.0f);
    run(&w, 2000);
    const view_step_t r = view_update(&w.s, false, 0.0f, 0.0f, 0.0f, 5);
    CHECK(!r.set && w.s.last_ms > 5U, "a picture from the past is ignored");
    printf("VIEW_FRAME_TESTS %s failures=%d\n", s_fail ? "FAIL" : "PASS", s_fail);
    return s_fail ? 1 : 0;
}
