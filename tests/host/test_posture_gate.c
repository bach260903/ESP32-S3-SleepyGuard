/* Feature 004 T019 (D-020): host tests for components/posture_gate. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "posture_gate.h"

static int s_fail = 0;
#define CHECK(cond, msg)                                                   \
    do {                                                                   \
        if (!(cond)) {                                                     \
            printf("FAIL %s (line %d)\n", msg, __LINE__);                  \
            s_fail++;                                                      \
        }                                                                  \
    } while (0)

static const posture_gate_config_t CFG = {0.40f, 0.60f, 0.50f, 1.30f, 0.85f, 20.0f}; /* bringup_config.h */

/* baseline of the 2026-12-15 posture run: d 27.1 px, eye midpoint (177, 67), pitch 0.463 */
static posture_baseline_t base(void)
{
    posture_baseline_t b = {true, {27.1f, 177.0f, 67.0f, 0.463f, 0.0f}};
    return b;
}

static posture_t at(float scale, float dx, float dy, float pitch_ratio, float roll)
{
    const posture_baseline_t b = base();
    posture_t p = {b.base.d * scale, b.base.cx + dx * b.base.d, b.base.cy + dy * b.base.d,
                   b.base.pitch * pitch_ratio, roll};
    return p;
}

static void test_config(void)
{
    CHECK(posture_gate_config_valid(&CFG), "default config valid");
    posture_gate_config_t bad = CFG;
    bad.min_scale = 1.1f;
    CHECK(!posture_gate_config_valid(&bad), "min scale above 1");
    bad = CFG;
    bad.max_scale = 0.9f;
    CHECK(!posture_gate_config_valid(&bad), "max scale below 1");
    bad = CFG;
    bad.max_dy = 0.0f;
    CHECK(!posture_gate_config_valid(&bad), "zero dy limit");
    bad = CFG;
    bad.tip_pitch_ratio = 1.2f;
    CHECK(!posture_gate_config_valid(&bad), "tip ratio above 1");
    bad = CFG;
    bad.tilt_roll_deg = 0.0f;
    CHECK(!posture_gate_config_valid(&bad), "zero tilt limit");
}

static void test_baseline(void)
{
    posture_baseline_t b;
    CHECK(!posture_baseline_from(NULL, 0, &b) && !b.valid, "no samples: invalid");
    const posture_t s[5] = {
        {27, 170, 60, 0.40f, -2}, {30, 180, 70, 0.50f, 1}, {26, 175, 66, 0.46f, 0},
        {99, 400, 200, 2.00f, 40}, /* one outlier (a glance away) */
        {28, 178, 68, 0.47f, 2},
    };
    CHECK(posture_baseline_from(s, 5, &b) && b.valid, "five samples: valid");
    CHECK(b.base.d == 28.0f && b.base.cx == 178.0f && b.base.cy == 68.0f, "medians of d, cx, cy");
    CHECK(fabsf(b.base.pitch - 0.47f) < 1e-6f && b.base.roll_deg == 1.0f, "medians of pitch and roll");
    const posture_t two[2] = {{20, 100, 50, 0.4f, 0}, {30, 110, 60, 0.6f, 10}};
    CHECK(posture_baseline_from(two, 2, &b) && b.base.d == 25.0f && fabsf(b.base.pitch - 0.5f) < 1e-6f,
          "even count: mean of the middle two");
    const posture_t zero[1] = {{0, 100, 50, 0.4f, 0}};
    CHECK(!posture_baseline_from(zero, 1, &b) && !b.valid, "no eye distance: invalid");
}

static void test_classify(void)
{
    const posture_baseline_t b = base();
    posture_t p = at(1.0f, 0.0f, 0.0f, 1.0f, 0.0f);
    CHECK(posture_classify(&CFG, &b, &p) == POSTURE_NORMAL, "at the baseline: NORMAL");
    p = at(1.05f, 0.2f, 0.35f, 1.1f, 5.0f);
    CHECK(posture_classify(&CFG, &b, &p) == POSTURE_NORMAL, "small moves: NORMAL");
    /* the phone steps of the posture run */
    p = at(1.00f, -0.02f, 0.94f, 1.20f, 0.0f);
    CHECK(posture_classify(&CFG, &b, &p) == POSTURE_AWAY, "phone at the chest (face 0.94 d lower): AWAY");
    p = at(0.97f, -0.24f, 1.42f, 1.15f, 0.0f);
    CHECK(posture_classify(&CFG, &b, &p) == POSTURE_AWAY, "phone in the lap (1.42 d lower): AWAY");
    p = at(1.0f, 0.0f, -0.45f, 1.0f, 0.0f);
    CHECK(posture_classify(&CFG, &b, &p) == POSTURE_AWAY, "face higher by 0.45 d: AWAY");
    p = at(1.0f, 0.65f, 0.0f, 1.0f, 0.0f);
    CHECK(posture_classify(&CFG, &b, &p) == POSTURE_AWAY, "face sideways by 0.65 d: AWAY");
    p = at(1.18f, 0.13f, -0.77f, 0.98f, 0.0f);
    CHECK(posture_classify(&CFG, &b, &p) == POSTURE_AWAY, "lean forward: AWAY");
    p = at(1.35f, 0.0f, 0.0f, 1.0f, 0.0f);
    CHECK(posture_classify(&CFG, &b, &p) == POSTURE_AWAY, "face 1.35x bigger: AWAY");
    p = at(0.45f, 0.0f, 0.0f, 1.0f, 0.0f);
    CHECK(posture_classify(&CFG, &b, &p) == POSTURE_AWAY, "face 0.45x smaller (moved far back): AWAY");
    /* frames of the simulated head drop where the pitch read normal: the face shrinks, it must not gate */
    p = at(0.55f, -0.07f, 0.04f, 0.86f, 0.0f);
    CHECK(posture_classify(&CFG, &b, &p) != POSTURE_AWAY, "head drop frame (0.55x, pitch 0.86): not AWAY");
    p = at(0.52f, 0.09f, 0.13f, 1.00f, 0.0f);
    CHECK(posture_classify(&CFG, &b, &p) != POSTURE_AWAY, "head drop frame (0.52x, pitch 1.00): not AWAY");
    /* nod signs win: the simulated head drop of the posture run (pitch 0.57-0.76, face 0.52-0.66) */
    p = at(0.60f, -0.26f, -0.20f, 0.70f, 0.0f);
    CHECK(posture_classify(&CFG, &b, &p) == POSTURE_NOD, "head drop (pitch 0.70, smaller): NOD");
    p = at(1.0f, 0.0f, 0.9f, 0.80f, 0.0f);
    CHECK(posture_classify(&CFG, &b, &p) == POSTURE_NOD, "face low with the head tipped forward: NOD, not AWAY");
    p = at(1.0f, 0.0f, 0.0f, 0.84f, 0.0f);
    CHECK(posture_classify(&CFG, &b, &p) == POSTURE_NOD, "pitch 0.84: NOD");
    p = at(1.0f, 0.0f, 0.0f, 0.86f, 0.0f);
    CHECK(posture_classify(&CFG, &b, &p) == POSTURE_NORMAL, "pitch 0.86: NORMAL");
    p = at(1.0f, 0.0f, 0.5f, 1.0f, 25.0f);
    CHECK(posture_classify(&CFG, &b, &p) == POSTURE_NOD, "head tilted 25 deg: NOD");
    p = at(1.0f, 0.0f, 0.0f, 1.0f, -21.0f);
    CHECK(posture_classify(&CFG, &b, &p) == POSTURE_NOD, "head tilted -21 deg: NOD");
    /* no baseline or no eye distance: never gate */
    const posture_baseline_t none = {false, {0}};
    p = at(1.0f, 0.0f, 1.5f, 1.2f, 0.0f);
    CHECK(posture_classify(&CFG, &none, &p) == POSTURE_NORMAL, "no baseline: NORMAL");
    p.d = 0.0f;
    CHECK(posture_classify(&CFG, &b, &p) == POSTURE_NORMAL, "no eye distance: NORMAL");
    /* a baseline without a usable pitch skips the pitch test only */
    posture_baseline_t flat = base();
    flat.base.pitch = 0.0f;
    p = at(1.0f, 0.0f, 0.9f, 1.0f, 0.0f);
    p.pitch = 0.1f;
    CHECK(posture_classify(&CFG, &flat, &p) == POSTURE_AWAY, "no base pitch: still AWAY by position");
    CHECK(strcmp(posture_class_name(POSTURE_AWAY), "AWAY") == 0 && strcmp(posture_class_name(POSTURE_NOD), "NOD") == 0,
          "names");
}

/* ---------------------------------------------------------------- D-028: the driving postures of a trip */
static const posture_learn_config_t LEARN = {30000U, 3000U, 0.35f, 0.80f, 3.0f, 20000U}; /* bringup_config.h */

typedef struct {
    posture_model_t m;
    uint64_t t;
    posture_frame_t r; /* of the last frame */
    unsigned away, unused, learned, frames;
} trip_t;

static trip_t trip(void)
{
    trip_t d;
    memset(&d, 0, sizeof d);
    const posture_baseline_t b = base();
    posture_model_init(&d.m, &b);
    return d;
}

/* ms of frames at (dx, dy) eye distances from the calibration, eyes open for `open` of every 10 frames */
static void drive(trip_t *d, uint64_t ms, float scale, float dx, float dy, unsigned open)
{
    d->away = d->unused = d->frames = 0;
    for (const uint64_t end = d->t + ms; d->t < end; d->t += 60U) {
        const posture_t p = at(scale, dx, dy, 1.0f, 0.0f);
        d->r = posture_model_frame(&d->m, &CFG, &LEARN, &p, true, d->frames % 10U < open, d->t);
        d->frames++;
        d->away += d->r.cls == POSTURE_AWAY;
        d->unused += !d->r.use_eyes;
        d->learned += d->r.learned;
        CHECK(!d->r.learned || d->r.cls == POSTURE_NORMAL, "the frame that completes a posture is NORMAL already");
    }
}

static void test_model(void)
{
    CHECK(posture_learn_config_valid(&LEARN) && !posture_learn_config_valid(NULL), "learn config");
    posture_learn_config_t bad = LEARN;
    bad.min_open = 1.2f;
    CHECK(!posture_learn_config_valid(&bad), "open share above 1");
    bad = LEARN;
    bad.gap_ms = 40000U;
    CHECK(!posture_learn_config_valid(&bad), "gap longer than the posture");

    trip_t d = trip();
    drive(&d, 5000, 1.0f, 0.0f, 0.1f, 10);
    CHECK(d.away == 0 && d.unused == 0, "driving posture: NORMAL");
    /* sits 3 cm lower for the rest of the trip */
    drive(&d, 29000, 1.0f, 0.0f, 0.45f, 9);
    CHECK(d.away == d.frames && d.learned == 0, "a new posture is AWAY at first");
    drive(&d, 5000, 1.0f, 0.0f, 0.45f, 9); /* 3 s more: a glance is not a new posture */
    CHECK(d.learned == 1 && d.r.cls == POSTURE_NORMAL, "after 30 s with open eyes it is a driving posture");
    drive(&d, 60000, 1.0f, 0.0f, 0.45f, 0);
    CHECK(d.away == 0, "eyes closed there: no gate any more");
    drive(&d, 5000, 1.0f, 0.0f, 0.0f, 10);
    CHECK(d.away == 0, "the calibrated posture stays known");
    drive(&d, 5000, 1.0f, 0.0f, 1.2f, 0);
    CHECK(d.away == d.frames, "looking down at a phone is still AWAY");

    /* on the edge of the gate: frames flicker between NORMAL and AWAY */
    d = trip();
    for (int i = 0; i < 340; i++) drive(&d, 120, 1.0f, 0.0f, i % 2 ? 0.36f : 0.46f, 10);
    CHECK(d.learned == 1 && d.r.cls == POSTURE_NORMAL, "a posture on the edge is learned too");
    /* sleepy: 5 s closed out of every 30 s */
    d = trip();
    for (int i = 0; i < 2; i++) {
        drive(&d, 25000, 1.0f, 0.0f, 0.5f, 10);
        drive(&d, 5000, 1.0f, 0.0f, 0.5f, 0);
    }
    CHECK(d.learned == 1, "closures now and then do not prevent it");
    /* mirror checks */
    d = trip();
    for (int i = 0; i < 4; i++) {
        drive(&d, 8000, 1.0f, 0.0f, 0.5f, 10);
        drive(&d, 2000, 1.0f, 1.2f, 0.3f, 10);
    }
    CHECK(d.learned == 1, "short glances elsewhere do not start it again");
    /* driving posture, then away for longer: the new place counts from its own start */
    d = trip();
    drive(&d, 25000, 1.0f, 0.0f, 0.5f, 10);
    drive(&d, 8000, 1.0f, 0.0f, 1.3f, 10);
    drive(&d, 22000, 1.0f, 0.0f, 1.3f, 10);
    CHECK(d.learned == 0, "two postures do not add up");
    drive(&d, 3000, 1.0f, 0.0f, 1.3f, 10);
    CHECK(d.learned == 1, "the second one after its own 30 s");

    /* a phone: the lowered eyes read as closed, or half the time */
    d = trip();
    drive(&d, 120000, 1.0f, 0.0f, 1.2f, 0);
    CHECK(d.learned == 0 && d.away == d.frames, "phone for 2 min: never a driving posture");
    drive(&d, 120000, 1.0f, 0.0f, 1.2f, 6);
    CHECK(d.learned == 0, "nor with the eyes open 6 of 10 frames");
    drive(&d, 5000, 1.0f, 0.0f, 0.0f, 0);
    CHECK(d.away == 0, "asleep in the calibrated posture: NORMAL");

    /* no eyes readable: nothing is learned */
    d = trip();
    for (; d.t < 60000U; d.t += 60U) {
        const posture_t p = at(1.0f, 0.0f, 0.8f, 1.0f, 0.0f);
        d.r = posture_model_frame(&d.m, &CFG, &LEARN, &p, false, false, d.t);
        d.learned += d.r.learned;
    }
    CHECK(d.learned == 0 && d.r.cls == POSTURE_AWAY, "unreadable eyes teach nothing");
    d = trip();
    for (; d.t < 60000U; d.t += 1000U) {
        const posture_t p = at(1.0f, 0.0f, 0.8f, 1.0f, 0.0f);
        d.learned += posture_model_frame(&d.m, &CFG, &LEARN, &p, true, true, d.t).learned;
    }
    CHECK(d.learned == 0, "nor does one frame a second");

    /* at most two learned postures, the calibrated one is never lost */
    d = trip();
    drive(&d, 32000, 1.0f, 0.0f, 0.8f, 10);
    drive(&d, 36000, 1.0f, 0.0f, 1.8f, 10);
    drive(&d, 36000, 1.0f, 1.5f, 0.0f, 10);
    CHECK(d.learned == 3, "three postures learned");
    drive(&d, 600, 1.0f, 0.0f, 0.0f, 10);
    CHECK(d.away == 0, "the calibrated one is still known");
    drive(&d, 600, 1.0f, 1.5f, 0.0f, 10);
    CHECK(d.away == 0, "and the newest");
    drive(&d, 600, 1.0f, 0.0f, 1.8f, 10);
    CHECK(d.away == 0, "and the one before");
    drive(&d, 600, 1.0f, 0.0f, 0.8f, 10);
    CHECK(d.away == d.frames, "the oldest learned one has made room");

    /* another person's face: its eyes are not used, for a while */
    d = trip();
    drive(&d, 3000, 1.0f, 0.0f, 0.0f, 10);
    drive(&d, 15000, 0.8f, 5.0f, 0.5f, 10);
    CHECK(d.away == d.frames && d.unused == d.frames, "a passenger: AWAY, eyes not used");
    drive(&d, 1000, 1.0f, 0.0f, 0.0f, 10);
    CHECK(d.unused == 0 && d.away == 0, "the driver is back");
    drive(&d, 15000, 0.8f, 5.0f, 0.5f, 10);
    CHECK(d.unused == d.frames, "the time of the first visit does not count");
    drive(&d, 6000, 0.8f, 5.0f, 0.5f, 10);
    CHECK(d.r.cls == POSTURE_NORMAL && d.r.use_eyes, "only that face for 20 s: the camera was moved, judge it");
    drive(&d, 60000, 0.8f, 5.0f, 0.5f, 0);
    CHECK(d.away == 0 && d.unused == 0 && d.learned == 0, "and keep judging it");
    drive(&d, 1000, 1.0f, 0.0f, 0.0f, 10);
    drive(&d, 1000, 0.8f, 5.0f, 0.5f, 10);
    CHECK(d.unused == d.frames, "a known posture seen: the other face is somebody else again");
    /* very small face in the driver's place */
    d = trip();
    drive(&d, 1000, 0.4f, 0.0f, 0.0f, 10);
    CHECK(d.unused == d.frames, "a face half the size is somebody further back");
    d = trip();
    posture_t other = at(0.8f, 5.0f, 0.5f, 0.7f, 25.0f);
    const posture_frame_t o = posture_model_frame(&d.m, &CFG, &LEARN, &other, true, true, 0);
    CHECK(!o.use_eyes && o.cls == POSTURE_AWAY, "another face whose head looks tipped is still another face");

    /* a dropping head stays a nod, whatever has been learned */
    d = trip();
    drive(&d, 32000, 1.0f, 0.0f, 0.5f, 10);
    posture_t p = at(0.9f, 0.0f, 0.9f, 0.75f, 0.0f);
    CHECK(posture_model_frame(&d.m, &CFG, &LEARN, &p, true, false, d.t).cls == POSTURE_NOD, "head drops: NOD");
    p = at(1.0f, 0.0f, 0.5f, 1.0f, 30.0f);
    CHECK(posture_model_frame(&d.m, &CFG, &LEARN, &p, true, false, d.t).cls == POSTURE_NOD, "head tilts: NOD");

    /* without a baseline the gate is off */
    posture_model_t m;
    const posture_baseline_t none = {false, {0, 0, 0, 0, 0}};
    posture_model_init(&m, &none);
    p = at(1.0f, 5.0f, 2.0f, 1.0f, 0.0f);
    const posture_frame_t f = posture_model_frame(&m, &CFG, &LEARN, &p, true, true, 1000);
    CHECK(f.cls == POSTURE_NORMAL && f.use_eyes && !f.learned, "no calibration posture: NORMAL");
}

int main(void)
{
    test_config();
    test_baseline();
    test_classify();
    test_model();
    printf("POSTURE_GATE_TESTS %s failures=%d\n", s_fail ? "FAIL" : "PASS", s_fail);
    return s_fail ? 1 : 0;
}
