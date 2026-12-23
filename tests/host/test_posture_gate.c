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

static const posture_gate_config_t CFG = {0.40f, 0.60f, 0.50f, 1.30f, 0.85f, 20.0f, 0.25f}; /* bringup_config.h */

/* baseline of the 2026-12-15 posture run: d 27.1 px, eye midpoint (177, 67), pitch 0.463 */
static posture_baseline_t base(void)
{
    posture_baseline_t b = {true, {27.1f, 177.0f, 67.0f, 0.463f, 0.0f, 0.05f}};
    return b;
}

static posture_t at(float scale, float dx, float dy, float pitch_ratio, float roll)
{
    const posture_baseline_t b = base();
    posture_t p = {b.base.d * scale, b.base.cx + dx * b.base.d, b.base.cy + dy * b.base.d,
                   b.base.pitch * pitch_ratio, roll, b.base.yaw};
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
    bad = CFG;
    bad.max_yaw = 0.0f;
    CHECK(!posture_gate_config_valid(&bad), "zero turn limit");
}

static void test_baseline(void)
{
    posture_baseline_t b;
    CHECK(!posture_baseline_from(NULL, 0, &b) && !b.valid, "no samples: invalid");
    const posture_t s[5] = {
        {27, 170, 60, 0.40f, -2, 0.02f}, {30, 180, 70, 0.50f, 1, -0.01f}, {26, 175, 66, 0.46f, 0, 0.05f},
        {99, 400, 200, 2.00f, 40, 0.60f}, /* one outlier (a glance away) */
        {28, 178, 68, 0.47f, 2, 0.03f},
    };
    CHECK(posture_baseline_from(s, 5, &b) && b.valid, "five samples: valid");
    CHECK(b.base.d == 28.0f && b.base.cx == 178.0f && b.base.cy == 68.0f, "medians of d, cx, cy");
    CHECK(fabsf(b.base.pitch - 0.47f) < 1e-6f && b.base.roll_deg == 1.0f && b.base.yaw == 0.03f, "medians of pitch, roll, yaw");
    const posture_t two[2] = {{20, 100, 50, 0.4f, 0, 0}, {30, 110, 60, 0.6f, 10, 0}};
    CHECK(posture_baseline_from(two, 2, &b) && b.base.d == 25.0f && fabsf(b.base.pitch - 0.5f) < 1e-6f,
          "even count: mean of the middle two");
    const posture_t zero[1] = {{0, 100, 50, 0.4f, 0, 0}};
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
    /* D-030: turned head. Looking ahead the yaw stayed within 0.13 of its median in 9 of 10 pictures */
    p = at(1.0f, 0.0f, 0.0f, 1.0f, 0.0f);
    p.yaw = b.base.yaw + 0.20f;
    CHECK(posture_classify(&CFG, &b, &p) == POSTURE_NORMAL, "head turned a little: NORMAL");
    p.yaw = b.base.yaw + 0.30f;
    CHECK(posture_classify(&CFG, &b, &p) == POSTURE_AWAY, "head turned: AWAY");
    p.yaw = b.base.yaw - 0.30f;
    CHECK(posture_classify(&CFG, &b, &p) == POSTURE_AWAY, "to the other side: AWAY");
    p = at(1.0f, 0.0f, 0.0f, 0.80f, 0.0f);
    p.yaw = b.base.yaw + 0.40f;
    CHECK(posture_classify(&CFG, &b, &p) == POSTURE_NOD, "turned and tipped forward: NOD wins");
    p = at(1.0f, 0.0f, 0.0f, 1.0f, 24.0f);
    p.yaw = b.base.yaw + 0.40f;
    CHECK(posture_classify(&CFG, &b, &p) == POSTURE_NOD, "turned and on the shoulder: NOD wins");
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
static const posture_learn_config_t LEARN = {30000U, 3000U, 0.35f, 0.50f, 3.0f, 20000U, 750U}; /* bringup_config.h */

typedef struct {
    posture_model_t m;
    uint64_t t;
    posture_frame_t r; /* of the last frame */
    unsigned away, unused, gone, learned, frames;
    float yaw; /* added to the calibrated one */
    uint32_t closed_ms; /* the running closure, as the eye decision reports it */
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
    d->away = d->unused = d->gone = d->frames = 0;
    for (const uint64_t end = d->t + ms; d->t < end; d->t += 60U) {
        posture_t p = at(scale, dx, dy, 1.0f, 0.0f);
        p.yaw += d->yaw;
        d->r = posture_model_frame(&d->m, &CFG, &LEARN, &p, true, d->frames % 10U < open, d->closed_ms, d->t);
        d->frames++;
        d->away += d->r.cls == POSTURE_AWAY;
        d->unused += !d->r.use_eyes;
        d->gone += !d->r.face;
        d->learned += d->r.learned;
        CHECK(!d->r.learned || d->r.cls == POSTURE_NORMAL, "the frame that completes a posture is NORMAL already");
    }
}

/* the same, in a new place 0.5 to 1.3 eye distances lower every 2 s */
static void restless(trip_t *d, uint64_t ms, unsigned open)
{
    static const float PLACE[4] = {0.5f, 1.3f, 0.9f, 1.7f};
    unsigned away = 0, frames = 0;
    for (const uint64_t end = d->t + ms; d->t < end;) {
        drive(d, 2000, 1.0f, 0.0f, PLACE[d->t / 2000U % 4U], open);
        away += d->away;
        frames += d->frames;
    }
    d->away = away;
    d->frames = frames;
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
    /* very sleepy, glasses: 4 s closed out of every 15 s, or open eyes misread as well */
    d = trip();
    for (int i = 0; i < 3; i++) {
        drive(&d, 11000, 1.0f, 0.0f, 0.5f, 10);
        drive(&d, 4000, 1.0f, 0.0f, 0.5f, 0);
    }
    CHECK(d.learned == 1, "a sleepy driver's posture is learned too");
    d = trip();
    drive(&d, 32000, 1.0f, 0.0f, 0.5f, 6);
    CHECK(d.learned == 1, "eyes read open in 6 of 10 pictures: learned");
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

    /* D-030: mirrors and side roads are AWAY and teach nothing; a driving direction beside the camera is learned */
    d = trip();
    for (int i = 0; i < 10; i++) {
        d.yaw = 0.0f;
        drive(&d, 8000, 1.0f, 0.0f, 0.0f, 10);
        CHECK(d.away == 0, "looking ahead");
        d.yaw = i % 2 ? 0.4f : -0.4f;
        drive(&d, 2000, 1.0f, 0.1f, 0.0f, 3);
        CHECK(d.away == d.frames, "a look into the mirror: AWAY");
    }
    CHECK(d.learned == 0, "mirrors are no driving posture");
    d.yaw = 0.0f;
    drive(&d, 5000, 1.0f, 0.0f, 0.0f, 10);
    d.yaw = 0.35f;
    drive(&d, 29000, 1.0f, 0.0f, 0.0f, 9);
    CHECK(d.away == d.frames, "looks past the camera all the time: AWAY at first");
    drive(&d, 6000, 1.0f, 0.0f, 0.0f, 9);
    CHECK(d.learned == 1 && d.r.cls == POSTURE_NORMAL, "learned after 30 s with open eyes");
    d.yaw = 0.0f;
    drive(&d, 1000, 1.0f, 0.0f, 0.0f, 10);
    CHECK(d.away == 0, "the calibrated direction stays known");
    d.yaw = -0.35f;
    drive(&d, 1000, 1.0f, 0.0f, 0.0f, 10);
    CHECK(d.away == d.frames, "the other side does not");
    /* the learned direction is the mean of the time, not where it began; one near the edge of the calibrated is learned too */
    d = trip();
    drive(&d, 5000, 1.0f, 0.0f, 0.0f, 10);
    d.yaw = 0.30f;
    drive(&d, 4000, 1.0f, 0.0f, 0.0f, 10);
    d.yaw = 0.42f;
    drive(&d, 32000, 1.0f, 0.0f, 0.0f, 10);
    CHECK(d.learned == 1, "a direction that settles is learned");
    d.yaw = 0.62f;
    drive(&d, 1000, 1.0f, 0.0f, 0.0f, 10);
    CHECK(d.away == 0, "around its mean");
    d = trip();
    d.yaw = 0.18f;
    drive(&d, 32000, 1.0f, 0.0f, 0.0f, 10);
    CHECK(d.learned == 1, "a direction near the edge is learned");
    d.yaw = 0.38f;
    drive(&d, 1000, 1.0f, 0.0f, 0.0f, 10);
    CHECK(d.away == 0, "so that the frames beyond the edge are NORMAL too");

    /* a phone: the lowered eyes read as closed, or half the time */
    d = trip();
    drive(&d, 120000, 1.0f, 0.0f, 1.2f, 0);
    CHECK(d.learned == 0 && d.away == d.frames, "phone for 2 min: never a driving posture");
    drive(&d, 600000, 1.0f, 0.0f, 1.2f, 2);
    CHECK(d.learned == 0 && d.away == d.frames, "nor in 10 min with the eyes read open in 2 of 10 pictures");
    drive(&d, 120000, 1.0f, 0.0f, 1.2f, 4);
    CHECK(d.learned == 0 && d.away == d.frames, "or in 4 of 10");
    drive(&d, 5000, 1.0f, 0.0f, 0.0f, 0);
    CHECK(d.away == 0, "asleep in the calibrated posture: NORMAL");

    /* restless: a new place every 2 s, never one for 30 s. Held back at first, but not for the whole trip */
    d = trip();
    restless(&d, 28000, 7);
    CHECK(d.away == d.frames, "restless outside the known postures: AWAY at first");
    restless(&d, 6000, 7);
    restless(&d, 60000, 7);
    CHECK(d.away == 0 && d.learned == 0, "after 30 s with open eyes most of the time: judged as usual");
    drive(&d, 2000, 1.0f, 0.0f, 0.0f, 10);
    restless(&d, 5000, 7);
    CHECK(d.away == 0, "2 s in the calibrated posture change nothing");
    drive(&d, 2000, 1.0f, 0.0f, 0.0f, 10);
    restless(&d, 5000, 7);
    CHECK(d.away == 0, "nor do 2 s twice");
    drive(&d, 4000, 1.0f, 0.0f, 0.0f, 10);
    restless(&d, 5000, 7);
    CHECK(d.away == d.frames, "after 3 s there the time starts again");
    restless(&d, 60000, 7);
    CHECK(d.r.cls == POSTURE_NORMAL, "judged as usual again");
    drive(&d, 25000, 1.0f, 0.0f, 1.3f, 1);
    drive(&d, 60000, 1.0f, 0.0f, 1.3f, 1);
    CHECK(d.away == d.frames, "then a phone: held back again as soon as the eyes read closed most of the time");
    d = trip();
    restless(&d, 300000, 4);
    CHECK(d.away == d.frames, "a phone that moves about is held back all the time");
    d = trip();
    drive(&d, 1000, 1.0f, 0.0f, 1.2f, 10);
    d.t += 40000U; /* no face for 40 s */
    drive(&d, 1000, 1.0f, 0.0f, 1.2f, 0);
    CHECK(d.r.cls == POSTURE_NORMAL, "a gap does not wipe out what was read before it");
    drive(&d, 25000, 1.0f, 0.0f, 1.2f, 0);
    CHECK(d.r.cls == POSTURE_AWAY, "but half a minute of closed readings does");

    /* no eyes readable: nothing is learned */
    d = trip();
    for (; d.t < 60000U; d.t += 60U) {
        const posture_t p = at(1.0f, 0.0f, 0.8f, 1.0f, 0.0f);
        d.r = posture_model_frame(&d.m, &CFG, &LEARN, &p, false, false, 0U, d.t);
        d.learned += d.r.learned;
        d.away += d.r.cls == POSTURE_AWAY;
        d.frames++;
    }
    CHECK(d.away == d.frames, "eyes never read: AWAY all the time (there is nothing to hold back)");
    CHECK(d.learned == 0 && d.r.cls == POSTURE_AWAY, "unreadable eyes teach nothing");
    d = trip();
    for (; d.t < 60000U; d.t += 1000U) {
        const posture_t p = at(1.0f, 0.0f, 0.8f, 1.0f, 0.0f);
        d.learned += posture_model_frame(&d.m, &CFG, &LEARN, &p, true, true, 0U, d.t).learned;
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
    CHECK(d.away == d.frames && d.unused == d.frames && d.gone == d.frames, "a passenger: as if there were no face");
    drive(&d, 1000, 1.0f, 0.0f, 0.0f, 10);
    CHECK(d.unused == 0 && d.away == 0, "the driver is back");
    drive(&d, 15000, 0.8f, 5.0f, 0.5f, 10);
    CHECK(d.unused == d.frames, "the time of the first visit does not count");
    drive(&d, 6000, 0.8f, 5.0f, 0.5f, 10);
    CHECK(d.r.cls == POSTURE_NORMAL && d.r.use_eyes && d.r.face, "only that face for 20 s: the camera was moved, judge it");
    drive(&d, 60000, 0.8f, 5.0f, 0.5f, 0);
    CHECK(d.away == 0 && d.unused == 0 && d.learned == 0, "and keep judging it");
    drive(&d, 1000, 1.0f, 0.0f, 0.0f, 10);
    drive(&d, 1000, 0.8f, 5.0f, 0.5f, 10);
    CHECK(d.unused == d.frames, "a known posture seen: the other face is somebody else again");
    /* straight down, however far: the driver who slumps */
    d = trip();
    drive(&d, 5000, 1.0f, 0.0f, 3.5f, 0);
    CHECK(d.unused == 0 && d.gone == 0, "3.5 eye distances lower is the driver");
    /* the driver's eyes had been closed for a while when he went out of view */
    d = trip();
    drive(&d, 1000, 1.0f, 0.0f, 0.0f, 0);
    d.closed_ms = 900;
    drive(&d, 60, 1.0f, 0.0f, 0.0f, 0);
    d.closed_ms = 1500;
    drive(&d, 15000, 0.8f, 5.0f, 0.5f, 10);
    CHECK(d.gone == 0 && d.unused == d.frames, "an alarm was sounding: a face, but its eyes say nothing");
    drive(&d, 6000, 0.8f, 5.0f, 0.5f, 10);
    CHECK(d.r.use_eyes, "for 20 s");
    /* a blink, then out of view for 2 s before the passenger is found: the blink has not grown */
    d = trip();
    d.closed_ms = 120;
    drive(&d, 60, 1.0f, 0.0f, 0.0f, 0);
    d.t += 1500U;
    d.closed_ms = 1700;
    drive(&d, 5000, 0.8f, 5.0f, 0.5f, 10);
    CHECK(d.gone == d.frames, "a blink before leaving the seat keeps nothing running");
    d = trip();
    d.closed_ms = 900;
    drive(&d, 60, 1.0f, 0.0f, 0.0f, 0);
    d.t += 3000U;
    d.closed_ms = 0; /* the closure has ended with NO_FACE in between */
    drive(&d, 5000, 0.8f, 5.0f, 0.5f, 10);
    CHECK(d.gone == d.frames, "nothing is running any more: no face");
    /* very small face in the driver's place */
    d = trip();
    drive(&d, 1000, 0.4f, 0.0f, 0.0f, 10);
    CHECK(d.unused == d.frames, "a face half the size is somebody further back");
    /* the driver's own head turned far to the side: the eyes come close together, the nose stays as far below them */
    d = trip();
    posture_t side = at(0.45f, 0.4f, 0.0f, 2.0f, 0.0f);
    side.yaw += 0.6f;
    const posture_frame_t turned = posture_model_frame(&d.m, &CFG, &LEARN, &side, true, true, 0U, 0);
    CHECK(turned.face && turned.use_eyes && turned.cls == POSTURE_AWAY, "a head turned far to the side is the driver's");
    side = at(0.45f, 5.0f, 0.0f, 2.0f, 0.0f);
    CHECK(!posture_model_frame(&d.m, &CFG, &LEARN, &side, true, true, 0U, 60).use_eyes, "but not one far beside him");
    /* D-034: the known posture was taken too early, while he sat down farther from the camera: the larger face 3.6 of the
     * small eye distances beside it is he (start 16 of 2026-12-23), one 6 of them away is not */
    d = trip();
    side = at(1.7f, 3.6f, 0.5f, 1.0f, 0.0f);
    const posture_frame_t closer = posture_model_frame(&d.m, &CFG, &LEARN, &side, true, true, 0U, 0);
    CHECK(closer.face && closer.use_eyes && closer.cls == POSTURE_AWAY, "sat down closer to the camera: still the driver");
    side = at(1.7f, 6.0f, 0.5f, 1.0f, 0.0f);
    CHECK(!posture_model_frame(&d.m, &CFG, &LEARN, &side, true, true, 0U, 60).use_eyes, "somebody else leaning forward is not");
    d = trip();
    posture_t other = at(0.8f, 5.0f, 0.5f, 0.7f, 25.0f);
    const posture_frame_t o = posture_model_frame(&d.m, &CFG, &LEARN, &other, true, true, 0U, 0);
    CHECK(!o.use_eyes && o.cls == POSTURE_AWAY, "another face whose head looks tipped is still another face");

    /* a dropping head stays a nod, whatever has been learned */
    d = trip();
    drive(&d, 32000, 1.0f, 0.0f, 0.5f, 10);
    posture_t p = at(0.9f, 0.0f, 0.9f, 0.75f, 0.0f);
    CHECK(posture_model_frame(&d.m, &CFG, &LEARN, &p, true, false, 0U, d.t).cls == POSTURE_NOD, "head drops: NOD");
    p = at(1.0f, 0.0f, 0.5f, 1.0f, 30.0f);
    CHECK(posture_model_frame(&d.m, &CFG, &LEARN, &p, true, false, 0U, d.t).cls == POSTURE_NOD, "head tilts: NOD");

    /* without a baseline the gate is off */
    posture_model_t m;
    const posture_baseline_t none = {false, {0, 0, 0, 0, 0, 0}};
    posture_model_init(&m, &none);
    p = at(1.0f, 5.0f, 2.0f, 1.0f, 0.0f);
    const posture_frame_t f = posture_model_frame(&m, &CFG, &LEARN, &p, true, true, 0U, 1000);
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
