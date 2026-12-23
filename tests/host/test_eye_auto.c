/* Feature 011 (D-034): host tests for components/eye_calib/eye_auto: the start of the watch without any beeps to follow,
 * and the threshold that follows the way the open eyes of the driver read. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "eye_auto.h"

static int s_fail = 0;
#define CHECK(cond, msg)                                                   \
    do {                                                                   \
        if (!(cond)) {                                                     \
            printf("FAIL %s (line %d)\n", msg, __LINE__);                  \
            s_fail++;                                                      \
        }                                                                  \
    } while (0)

/* main/bringup_config.h */
static const eye_auto_config_t CFG = {3000U, 400U, 15000U, 0.35f, 0.60f, 60000U, 0.40f, 0.25f, 0.92f, 0.60f, 0.60f, 0.20f, 0.80f, 0.10f};
#define FRAME 70U /* 14 pictures a second, as on the board with both eye models */

static eye_auto_t s_a;
static uint64_t s_t;
static bool s_closed; /* the state that the eye decision would have */
static eye_auto_event_t s_ev;
static uint64_t s_ev_ms;
static int s_nev;

static void begin(void)
{
    s_t = 1000U;
    eye_auto_init(&s_a, &CFG, s_t);
    s_closed = false;
    s_nev = 0;
    s_ev = EYE_AUTO_NONE;
}

static void frame(float p, float dx, float dy, float d)
{
    const posture_t pose = {d, 160.0f + 27.0f * dx, 80.0f + 27.0f * dy, 0.45f, 0.0f, 0.02f};
    const eye_auto_event_t ev = eye_auto_frame(&s_a, &pose, p, s_closed, s_t);
    if (ev != EYE_AUTO_NONE) {
        s_ev = ev;
        s_ev_ms = s_t;
        s_nev++;
    }
    s_closed = p >= s_a.thr ? true : (p < s_a.thr - s_a.hyst ? false : s_closed);
    s_t += FRAME;
}

static void run(uint32_t ms, float p, float dx, float dy)
{
    for (const uint64_t end = s_t + ms; s_t < end;) frame(p, dx, dy, 27.0f);
}

static float noise(void)
{
    return (float)(rand() % 1000) / 1000.0f;
}

static void test_config(void)
{
    CHECK(eye_auto_config_valid(&CFG), "settings of the firmware");
    CHECK(!eye_auto_config_valid(NULL), "none");
    eye_auto_config_t b = CFG;
    b.gap_ms = 3000U;
    CHECK(!eye_auto_config_valid(&b), "a gap as long as the steady time");
    b = CFG;
    b.wait_ms = 3000U;
    CHECK(!eye_auto_config_valid(&b), "no time to wait");
    b = CFG;
    b.quantile = 1.0f;
    CHECK(!eye_auto_config_valid(&b), "quantile 1");
    b = CFG;
    b.at = 1.0f;
    CHECK(!eye_auto_config_valid(&b), "a threshold on the closed eyes");
    b = CFG;
    b.thr_max = 1.0f;
    CHECK(!eye_auto_config_valid(&b), "a threshold that nothing reaches");
    b = CFG;
    b.max_hyst = 0.25f;
    CHECK(!eye_auto_config_valid(&b), "a hysteresis below zero");
    b = CFG;
    b.closed_weight = 0.0f;
    CHECK(!eye_auto_config_valid(&b), "closures that never count: a wrong threshold would stay for ever");
    b = CFG;
    b.sure_at = 1.0f;
    CHECK(!eye_auto_config_valid(&b), "a sure level that no closed eyes reach");
    b.sure_at = -0.1f;
    CHECK(!eye_auto_config_valid(&b), "a sure level below the threshold");
    b.sure_at = 0.0f;
    CHECK(eye_auto_config_valid(&b), "sure from the threshold on: allowed");
}

static void test_start(void)
{
    /* sits still and looks ahead */
    begin();
    run(2900, 0.05f, 0.0f, 0.0f);
    CHECK(s_nev == 0, "not before 3 s");
    run(300, 0.05f, 0.0f, 0.0f);
    CHECK(s_nev == 1 && s_ev == EYE_AUTO_START && s_a.posture.valid, "still for 3 s: the watch begins");
    CHECK(fabsf(s_a.posture.base.d - 27.0f) < 0.1f && fabsf(s_a.posture.base.cx - 160.0f) < 0.1f &&
              fabsf(s_a.posture.base.cy - 80.0f) < 0.1f && fabsf(s_a.posture.base.pitch - 0.45f) < 0.01f &&
              fabsf(s_a.posture.base.yaw - 0.02f) < 0.01f, "in this posture");
    CHECK(fabsf(s_a.level - 0.05f) < 0.012f && fabsf(s_a.thr - 0.57f) < 0.01f && s_a.hyst == 0.10f, "threshold 0.57");
    CHECK(fabsf(s_a.sure - 0.78f) < 0.01f, "D-035: sure from 0.78 on, 60 % of the way from there to closed eyes");
    run(60000, 0.05f, 0.0f, 0.0f);
    CHECK(s_nev == 1, "once");

    /* gets in, puts the belt on: the posture is taken when he sits still */
    begin();
    for (int i = 0; i < 5; i++) run(2000, 0.1f, (float)(i % 2) * 1.2f, 0.4f * (float)i);
    CHECK(s_nev == 0, "moves about for 10 s");
    run(3300, 0.05f, 0.3f, 0.2f);
    CHECK(s_nev == 1 && s_a.posture.valid && fabsf(s_a.posture.base.cx - 168.1f) < 0.5f, "then the place where he sits");

    /* somebody who comes closer: another size is another place */
    begin();
    for (int i = 0; i < 30; i++) frame(0.05f, 0.0f, 0.0f, 15.0f);
    for (int i = 0; i < 40; i++) frame(0.05f, 0.0f, 0.0f, 25.0f);
    CHECK(s_nev == 0, "15 px, then 25 px: not 3 s in one place yet");
    for (int i = 0; i < 6; i++) frame(0.05f, 0.0f, 0.0f, 25.0f);
    CHECK(s_nev == 1 && fabsf(s_a.posture.base.d - 25.0f) < 0.1f, "the posture close up");

    /* never still: watched all the same after 15 s, the posture follows when there is one */
    begin();
    for (int i = 0; i < 8 && s_nev == 0; i++) run(2000, 0.1f, (float)(i % 2) * 1.2f, 0.0f);
    CHECK(s_nev == 1 && s_ev == EYE_AUTO_START && !s_a.posture.valid, "restless: starts without a posture");
    CHECK(s_ev_ms >= 16000U && s_ev_ms <= 16200U, "after 15 s");
    run(10000, 0.05f, 0.5f, 0.0f);
    CHECK(s_nev == 2 && s_ev == EYE_AUTO_POSTURE && s_a.posture.valid, "a posture later");
    run(30000, 0.05f, 0.0f, 0.0f);
    CHECK(s_nev == 2, "once");

    /* looks down at a phone, or sleeps, from the start */
    begin();
    run(14900, 0.93f, 0.0f, 1.2f);
    CHECK(s_nev == 0, "not a driving posture");
    run(300, 0.93f, 0.0f, 1.2f);
    CHECK(s_nev == 1 && !s_a.posture.valid && s_a.thr <= 0.80f && s_closed, "15 s: watched, and the eyes count as closed");
    run(4000, 0.05f, 0.0f, 0.0f);
    CHECK(s_ev == EYE_AUTO_POSTURE && fabsf(s_a.posture.base.cy - 80.0f) < 0.5f, "looks up: this is the driving posture");
    /* eyes closed for a while in the driving posture itself: what came before does not hold the start up */
    begin();
    run(10000, 0.93f, 0.0f, 0.0f);
    run(4500, 0.05f, 0.0f, 0.0f);
    CHECK(s_nev == 1 && s_a.posture.valid, "opens them: starts a few seconds later, with the posture");
    begin();
    run(14900, 0.93f, 0.0f, 1.2f);
    run(4400, 0.05f, 0.0f, 0.0f);
    run(26000, 0.05f, 0.0f, 0.0f);
    CHECK(s_a.thr < 0.60f, "and the threshold has come down half a minute later");
}

static void weak(uint32_t ms, unsigned on, unsigned off, float p)
{
    unsigned i = 0;
    for (const uint64_t end = s_t + ms; s_t < end; i++) {
        if (i % (on + off) < on) frame(p, 0.0f, 0.0f, 27.0f);
        else s_t += FRAME;
    }
}

static void test_weak(void)
{
    begin();
    weak(3400, 1, 2, 0.05f);
    CHECK(s_nev == 1 && s_a.posture.valid, "a face in every third picture is enough");
    begin();
    weak(14800, 3, 9, 0.05f);
    CHECK(s_nev == 0, "gaps of 0.6 s: never 3 s in a row");
    weak(1200, 3, 9, 0.05f);
    CHECK(s_nev == 1 && !s_a.posture.valid, "but not for ever");
    /* gone for a while: the next one starts from the beginning */
    begin();
    run(2500, 0.05f, 0.0f, 0.0f);
    s_t += 60000U;
    run(2500, 0.05f, 0.0f, 0.0f);
    CHECK(s_nev == 0, "3 s in one go");
    run(700, 0.05f, 0.0f, 0.0f);
    CHECK(s_nev == 1, "now");
    /* nothing from frames that are of no use */
    const posture_t none = {0};
    CHECK(eye_auto_frame(&s_a, &none, 0.9f, false, s_t) == EYE_AUTO_NONE && eye_auto_frame(NULL, &none, 0.9f, false, s_t) == EYE_AUTO_NONE,
          "no eye distance, no state");
    const float thr = s_a.thr;
    CHECK(eye_auto_frame(&s_a, &s_a.posture.base, 0.9f, false, 1000U) == EYE_AUTO_NONE && s_a.thr == thr, "time running back: ignored");
}

static void test_level(void)
{
    /* an alert driver: blinks of 0.2 s, 15 a minute, a glance at the speedometer now and then */
    begin();
    for (int i = 0; i < 40; i++) {
        for (int k = 0; k < 54; k++) frame(0.02f + 0.10f * noise(), 0.0f, 0.0f, 27.0f);
        run(210, 0.95f, 0.0f, 0.0f);
        if (i % 5 == 0) run(700, 0.8f, 0.0f, 0.0f);
    }
    CHECK(s_a.level < 0.09f && s_a.thr > 0.55f && s_a.thr < 0.60f, "blinks and glances do not move it");
    /* very sleepy: closed for 2 s of every 5 */
    float most = 0.0f;
    for (int i = 0; i < 60; i++) {
        run(3000, 0.05f, 0.0f, 0.0f);
        run(2000, 0.95f, 0.0f, 0.0f);
        most = s_a.thr > most ? s_a.thr : most;
    }
    CHECK(most < 0.62f, "nor closures for 40 % of the time");
    /* asleep, the closed eyes read only 0.70 behind glasses: they stay closed for as long as the alarm can sound */
    run(60000, 0.05f, 0.0f, 0.0f);
    run(62000, 0.70f, 0.0f, 0.0f);
    CHECK(s_closed && s_a.thr < 0.70f, "a closure of a minute does not become the new open");
    run(3000, 0.05f, 0.0f, 0.0f);
    CHECK(!s_closed, "awake again");

    /* glasses with reflections, eyes on a low screen: open eyes read 0.45, now and then more */
    begin();
    for (int i = 0; i < 900; i++) frame(0.30f + 0.30f * noise(), 0.0f, 0.0f, 24.0f);
    CHECK(s_a.level > 0.38f && s_a.level < 0.47f && s_a.thr > 0.70f && s_a.thr < 0.76f, "the threshold makes room for them");
    CHECK(fabsf(s_a.sure - (s_a.thr + 0.60f * (0.92f - s_a.thr))) < 1e-5f && s_a.sure > 0.83f, "the sure level goes along");
    run(2000, 0.93f, 0.0f, 0.0f);
    CHECK(s_closed, "closed eyes are still closed");
    /* the light changes: the open eyes read above the old threshold. Not stuck */
    begin();
    run(120000, 0.05f, 0.0f, 0.0f);
    run(1000, 0.66f, 0.0f, 0.0f);
    CHECK(s_closed, "taken for closed at first");
    run(170000, 0.66f, 0.0f, 0.0f);
    CHECK(!s_closed && s_a.thr == 0.80f, "open again within three minutes");
    /* and back */
    run(60000, 0.05f, 0.0f, 0.0f);
    CHECK(s_a.thr < 0.60f, "a minute after the light is good again");

    /* the same at 5 and at 20 pictures a second: time counts, not pictures */
    eye_auto_t slow, fast;
    eye_auto_init(&slow, &CFG, 0);
    eye_auto_init(&fast, &CFG, 0);
    const posture_t pose = {27.0f, 160.0f, 80.0f, 0.45f, 0.0f, 0.0f};
    for (uint32_t t = 0; t <= 90000U; t += 50U) {
        const float p = t % 10000U < 7000U ? 0.10f : 0.50f; /* 70 % and 30 % of the time */
        (void)eye_auto_frame(&fast, &pose, p, false, t);
        if (t % 200U == 0U) (void)eye_auto_frame(&slow, &pose, p, false, t);
    }
    CHECK(fabsf(fast.level - slow.level) < 0.01f, "the frame rate does not matter");
    /* nor for how long it takes to get used to something new */
    uint32_t t_slow = 0, t_fast = 0;
    for (uint32_t t = 90050U; t <= 200000U; t += 50U) {
        (void)eye_auto_frame(&fast, &pose, 0.50f, false, t);
        if (t % 200U == 0U) (void)eye_auto_frame(&slow, &pose, 0.50f, false, t);
        if (t_fast == 0U && fast.level > 0.45f) t_fast = t;
        if (t_slow == 0U && slow.level > 0.45f) t_slow = t;
    }
    CHECK(t_fast > 95000U && t_slow > 95000U && t_slow < t_fast + 1000U && t_fast < t_slow + 1000U, "the same time at both rates");
}

static void test_measured(void)
{
    begin();
    run(2000, 0.05f, 0.0f, 0.0f);
    eye_auto_measured(&s_a, 0.02f, 0.42f, true, s_t);
    CHECK(s_a.started && fabsf(s_a.thr - 0.26f) < 1e-5f && s_a.hyst == 0.10f, "measured 0.02 and 0.42: 0.26");
    CHECK(fabsf(s_a.sure - 0.356f) < 1e-5f, "sure for this driver: 0.36");
    run(10000, 0.05f, 0.0f, 0.0f);
    CHECK(s_nev == 0, "the start is over");
    run(120000, 0.11f, 0.0f, 0.0f);
    CHECK(s_a.thr > 0.28f && s_a.thr < 0.31f, "still follows the open eyes, with the measured closed ones");
    /* measured close together, then the open eyes read as high as the closed ones did */
    eye_auto_measured(&s_a, 0.10f, 0.30f, true, s_t);
    run(180000, 0.29f, 0.0f, 0.0f);
    CHECK(s_a.thr > s_a.level + 0.08f && !s_closed, "there is always room above the open eyes");
    CHECK(s_a.thr >= 0.30f && s_a.sure == s_a.thr, "a threshold on the closed eyes: nothing in doubt above it");
    /* measured, but nobody sat still */
    begin();
    eye_auto_measured(&s_a, 0.05f, 0.90f, false, s_t);
    run(3300, 0.05f, 0.4f, 0.0f);
    CHECK(s_nev == 1 && s_ev == EYE_AUTO_POSTURE && fabsf(s_a.posture.base.cx - 170.8f) < 0.5f, "the posture comes later");
}

static void test_random(void)
{
    /* whatever comes: the levels stay usable */
    srand(34);
    bool ok = true;
    for (int n = 0; n < 200; n++) {
        begin();
        if (n % 5 == 0) eye_auto_measured(&s_a, 0.3f * noise(), 0.4f + 0.6f * noise(), n % 2, s_t);
        for (int i = 0; i < 1500; i++) {
            if (rand() % 50 == 0) s_t += (uint64_t)(rand() % 20000);
            frame(rand() % 40 ? noise() : (rand() % 2 ? 0.0f : 1.0f), 3.0f * noise(), noise(), 14.0f + 30.0f * noise());
            ok = ok && s_a.thr >= 0.20f && s_a.thr <= 0.80f && s_a.hyst >= 0.02f && s_a.hyst <= 0.10f && s_a.level >= 0.0f &&
                 s_a.level <= 1.0f && s_a.sure >= s_a.thr && s_a.sure < 1.0f && isfinite(s_a.total);
        }
    }
    CHECK(ok, "300,000 random pictures: the levels stay within their limits");
}

int main(void)
{
    test_config();
    test_start();
    test_weak();
    test_level();
    test_measured();
    test_random();
    printf("EYE_AUTO_TESTS %s failures=%d\n", s_fail ? "FAIL" : "PASS", s_fail);
    return s_fail ? 1 : 0;
}
