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

int main(void)
{
    test_config();
    test_baseline();
    test_classify();
    printf("POSTURE_GATE_TESTS %s failures=%d\n", s_fail ? "FAIL" : "PASS", s_fail);
    return s_fail ? 1 : 0;
}
