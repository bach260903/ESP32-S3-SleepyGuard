/* Feature 005, D-021: drowsiness over minutes. Host test (gcc -std=c11 -Wall -Wextra -Werror). */
#include <stdio.h>
#include <string.h>

#include "drowsy_monitor.h"

static int s_fail = 0;
#define CHECK(cond, msg)                                                                                         \
    do {                                                                                                         \
        if (!(cond)) {                                                                                           \
            printf("FAIL %s (line %d)\n", msg, __LINE__);                                                        \
            s_fail++;                                                                                            \
        }                                                                                                        \
    } while (0)

/* bringup_config.h values */
static const drowsy_config_t CFG = {180U,    0.5f,  0.12f,   0.06f,    0.20f,    0.12f,   0.25f,  500U,   300000U,
                                    3U,      1500U, 900000U, 2U,       7200000U, 900000U, 300000U, 120000U,
                                    900000U, 3U};

/* frames at 10 fps from t0 to t1 (ms, exclusive); percent of them closed, spread evenly */
static void feed(drowsy_monitor_t *m, uint64_t t0, uint64_t t1, unsigned closed_pct, bool usable)
{
    unsigned i = 0U;
    for (uint64_t t = t0; t < t1; t += 100U, i++) {
        drowsy_frame(m, t, true, usable, (i % 100U) < closed_pct);
    }
}

static drowsy_advice_t at(drowsy_monitor_t *m, uint64_t t)
{
    return drowsy_update(m, t, true);
}

static void test_config(void)
{
    CHECK(drowsy_config_valid(&CFG), "default config valid");
    drowsy_config_t c = CFG;
    c.perclos_window_s = 0U;
    CHECK(!drowsy_config_valid(&c), "window 0 invalid");
    c = CFG;
    c.perclos_window_s = DROWSY_MAX_WINDOW_S + 1U;
    CHECK(!drowsy_config_valid(&c), "window above the bucket array invalid");
    c = CFG;
    c.perclos_l2 = 0.10f;
    CHECK(!drowsy_config_valid(&c), "level 2 PERCLOS must be above level 1");
    c = CFG;
    c.micro_l2_count = 1U;
    CHECK(!drowsy_config_valid(&c), "level 2 needs at least 2 microsleeps (one is level 1)");
    c = CFG;
    c.microsleep_ms = 500U;
    CHECK(!drowsy_config_valid(&c), "microsleep must be longer than a long blink");
    c = CFG;
    c.l1_repeat_ms = 30000U;
    CHECK(!drowsy_config_valid(&c), "level-1 repeat below the 60 s minimum gap invalid");
    CHECK(!drowsy_config_valid(NULL), "NULL invalid");
}

static void test_init(void)
{
    drowsy_monitor_t m;
    memset(&m, 0xA5, sizeof(m));
    drowsy_init(&m, &CFG, 1234);
    CHECK(m.started && m.start_ms == 1234 && m.last_face_ms == 1234 && !m.base_valid && !m.perclos_off &&
              m.n_long == 0U && m.n_micro == 0U && !m.latched_l2 && m.level == 0 && m.rests == 0U,
          "init sets every field");
    int nonzero = 0;
    for (unsigned i = 0; i < DROWSY_MAX_WINDOW_S; i++) nonzero += m.buckets[i].valid != 0U || m.buckets[i].closed != 0U;
    CHECK(nonzero == 0, "init clears the PERCLOS buckets");
    const drowsy_advice_t a = at(&m, 1234);
    CHECK(a.level == 0 && a.cue == DROWSY_CUE_NONE && a.perclos < 0.0f, "fresh monitor: level 0, no PERCLOS yet");
}

static void test_perclos(void)
{
    drowsy_monitor_t m;
    drowsy_init(&m, &CFG, 0);
    feed(&m, 0, 179000, 5U, true);
    CHECK(at(&m, 179000).perclos < 0.0f, "window not full before 180 s: no PERCLOS");
    feed(&m, 179000, 180000, 5U, true);
    drowsy_advice_t a = at(&m, 180000);
    CHECK(a.perclos > 0.04f && a.perclos < 0.06f && m.base_valid && m.base_perclos > 0.04f, "first full window: 5%, baseline");
    CHECK(a.level == 0 && a.cue == DROWSY_CUE_NONE, "alert driver: level 0");
    feed(&m, 180000, 360000, 15U, true);
    a = at(&m, 360000);
    CHECK(a.perclos > 0.14f && a.perclos < 0.16f, "next window 15%");
    CHECK(a.level == 1 && (a.reasons & DROWSY_R_PERCLOS1) && !(a.reasons & DROWSY_R_PERCLOS2) && a.cue == DROWSY_CUE_L1,
          "15% over a 5% baseline: level 1 and its cue");
    feed(&m, 360000, 540000, 30U, true);
    a = at(&m, 540000);
    CHECK(a.level == 2 && (a.reasons & DROWSY_R_PERCLOS2) && a.cue == DROWSY_CUE_L2, "30%: level 2 at once, its cue");
    feed(&m, 540000, 720000, 5U, true);
    a = at(&m, 720000);
    CHECK(a.level == 1 && (a.reasons & DROWSY_R_LATCH) && !(a.reasons & DROWSY_R_PERCLOS1),
          "back to 5%: level 2 seen, stays at least level 1 until a rest");
}

static void test_baseline(void)
{
    drowsy_monitor_t m;
    /* misreads (glasses): 14% at the start; 18% later is within the driver's own noise */
    drowsy_init(&m, &CFG, 0);
    feed(&m, 0, 180000, 14U, true);
    at(&m, 180000);
    feed(&m, 180000, 360000, 18U, true);
    drowsy_advice_t a = at(&m, 360000);
    CHECK(a.level == 0, "baseline 14%: 18% is no level (threshold 20%)");
    feed(&m, 360000, 540000, 22U, true);
    a = at(&m, 540000);
    CHECK(a.level == 1 && !(a.reasons & DROWSY_R_PERCLOS2), "baseline 14%: 22% is level 1, not 2 (threshold 26%)");
    /* unusable baseline: PERCLOS rules off */
    drowsy_init(&m, &CFG, 0);
    feed(&m, 0, 180000, 30U, true);
    at(&m, 180000);
    feed(&m, 180000, 360000, 60U, true);
    a = at(&m, 360000);
    CHECK(m.perclos_off && a.level == 0, "start-of-trip PERCLOS 30% (> 25%): PERCLOS ignored");
}

static void test_coverage_and_away(void)
{
    drowsy_monitor_t m;
    drowsy_init(&m, &CFG, 0);
    /* usable frames only 4 s out of every 10 s: coverage 40% */
    for (uint64_t s = 0; s < 360; s++) {
        if (s % 10U < 4U) feed(&m, s * 1000U, s * 1000U + 1000U, 50U, true);
        else feed(&m, s * 1000U, s * 1000U + 1000U, 0U, false);
    }
    drowsy_advice_t a = at(&m, 360000);
    CHECK(a.perclos < 0.0f && a.coverage < 0.45f && a.level == 0, "coverage 40%: no PERCLOS, no level");
    /* frames away from the posture (looking at a phone) do not count */
    drowsy_init(&m, &CFG, 0);
    feed(&m, 0, 180000, 5U, true);
    at(&m, 180000);
    feed(&m, 180000, 280000, 5U, true);
    feed(&m, 280000, 360000, 100U, false); /* eyes look closed while away: not usable */
    a = at(&m, 360000);
    CHECK(a.perclos > 0.04f && a.perclos < 0.06f && a.level == 0, "away frames leave PERCLOS at 5%");
}

static void test_closures(void)
{
    drowsy_monitor_t m;
    drowsy_init(&m, &CFG, 0);
    drowsy_closure(&m, 10000, 10499);
    CHECK(m.n_long == 0U, "499 ms: a normal blink");
    drowsy_closure(&m, 20000, 20500);
    drowsy_closure(&m, 30000, 31499);
    CHECK(m.n_long == 2U && m.n_micro == 0U, "500 and 1499 ms: long blinks");
    drowsy_advice_t a = at(&m, 40000);
    CHECK(a.level == 0 && a.long_count == 2U, "2 long blinks: no level");
    drowsy_closure(&m, 50000, 50600);
    drowsy_frame(&m, 60000, true, true, false);
    a = at(&m, 60000);
    CHECK(a.level == 1 && (a.reasons & DROWSY_R_LONG) && a.cue == DROWSY_CUE_L1, "3 long blinks in 5 min: level 1, cue");
    a = at(&m, 20500 + 300000);
    CHECK(a.long_count == 2U && a.level == 0, "the first one leaves the 5 min window: level 0");
    drowsy_closure(&m, 400000, 401500);
    CHECK(m.n_micro == 1U, "1500 ms: a microsleep");
    a = at(&m, 401600);
    CHECK(a.level == 1 && (a.reasons & DROWSY_R_MICRO1), "one microsleep: level 1");
    drowsy_closure(&m, 700000, 702000);
    drowsy_frame(&m, 702100, true, true, false);
    a = at(&m, 702100);
    CHECK(a.level == 2 && (a.reasons & DROWSY_R_MICRO2) && a.cue == DROWSY_CUE_L2, "two in 15 min: level 2, cue at once");
    a = at(&m, 401500 + 900000);
    CHECK(a.micro_count == 1U && a.level == 1, "first one ages out: level 1 (microsleep and latch)");
    a = at(&m, 702000 + 900000);
    CHECK(a.micro_count == 0U && a.level == 1 && (a.reasons & DROWSY_R_LATCH), "both aged out: latched level 1");
    drowsy_closure(&m, 5000, 4000);
    CHECK(m.n_micro == 2U && m.n_long == 3U, "end before start: ignored");
}

static void test_rest_and_drive(void)
{
    drowsy_monitor_t m;
    drowsy_init(&m, &CFG, 0);
    drowsy_closure(&m, 1000, 2600);
    drowsy_closure(&m, 3000, 4600);
    CHECK(at(&m, 5000).level == 2, "two microsleeps: level 2");
    drowsy_frame(&m, 6000, true, true, false);
    for (uint64_t t = 6100; t < 6000 + 900000; t += 1000) drowsy_frame(&m, t, false, false, false);
    CHECK(at(&m, 6000 + 899000).cue == DROWSY_CUE_NONE, "nobody in the seat: no cue");
    drowsy_frame(&m, 6000 + 900000, true, true, false);
    drowsy_advice_t a = at(&m, 6000 + 900000);
    CHECK(a.level == 0 && m.rests == 1U && m.n_micro == 0U && !m.latched_l2, "15 min without a face: a rest, all reset");
    /* driving time */
    drowsy_init(&m, &CFG, 0);
    for (uint64_t t = 0; t < 7200000; t += 1000) drowsy_frame(&m, t, true, true, false);
    CHECK(at(&m, 7199000).level == 0, "1 h 59 min 59 s: no level");
    drowsy_frame(&m, 7200000, true, true, false);
    a = at(&m, 7200000);
    CHECK(a.level == 1 && a.reasons == DROWSY_R_DRIVE && a.cue == DROWSY_CUE_BREAK, "2 h without a rest: level 1, break message");
}

static void test_cues(void)
{
    drowsy_monitor_t m;
    drowsy_init(&m, &CFG, 0);
    drowsy_closure(&m, 1000, 2600); /* microsleep: level 1 */
    drowsy_frame(&m, 3000, true, true, false);
    CHECK(at(&m, 3000).cue == DROWSY_CUE_L1, "first level-1 cue at once");
    CHECK(at(&m, 3100).cue == DROWSY_CUE_NONE, "not again right after");
    for (uint64_t t = 3100; t < 303000; t += 1000) drowsy_frame(&m, t, true, true, false);
    CHECK(at(&m, 302999).cue == DROWSY_CUE_NONE, "level 1: no repeat before 5 min");
    drowsy_frame(&m, 303000, true, true, false);
    CHECK(at(&m, 303000).cue == DROWSY_CUE_L1, "level 1 repeated after 5 min");
    drowsy_closure(&m, 304000, 306000); /* second microsleep: level 2 */
    drowsy_frame(&m, 306100, true, true, false);
    CHECK(at(&m, 306100).cue == DROWSY_CUE_L2, "rise to level 2: cue at once");
    for (uint64_t t = 306200; t <= 426100; t += 1000) drowsy_frame(&m, t, true, true, false);
    CHECK(at(&m, 426099).cue == DROWSY_CUE_NONE, "level 2: no repeat before 2 min");
    CHECK(at(&m, 426100).cue == DROWSY_CUE_L2, "level 2 repeated after 2 min");
    /* face gone: no cue */
    CHECK(at(&m, 426100 + 120000 + 5001).cue == DROWSY_CUE_NONE, "face gone > 5 s: no cue");
    /* a level that drops and rises again is not cued sooner than 60 s after the last cue */
    drowsy_init(&m, &CFG, 0);
    drowsy_closure(&m, 0, 600);
    drowsy_closure(&m, 1000, 1600);
    drowsy_closure(&m, 2000, 2600);
    drowsy_frame(&m, 3000, true, true, false);
    CHECK(at(&m, 3000).cue == DROWSY_CUE_L1, "3 long blinks: cue");
    for (uint64_t t = 3000; t <= 300600; t += 100) drowsy_frame(&m, t, true, true, false);
    CHECK(at(&m, 300600).level == 0, "long blinks aged out: level 0");
    drowsy_closure(&m, 301000, 301600);
    drowsy_closure(&m, 302000, 302600);
    drowsy_closure(&m, 303000, 303600);
    drowsy_frame(&m, 304000, true, true, false);
    const drowsy_advice_t r = at(&m, 304000);
    CHECK(r.level == 1 && r.cue == DROWSY_CUE_L1, "rise 5 min after the last cue: cue");
}

static void test_eye_events(void)
{
    drowsy_monitor_t m;
    drowsy_init(&m, &CFG, 0);
    drowsy_eye_opened(&m, 100, false);
    CHECK(m.n_long == 0U && m.n_micro == 0U, "OPEN without a closure: nothing");
    drowsy_eye_closed(&m, 1000, true);
    drowsy_eye_opened(&m, 1700, false);
    CHECK(m.n_long == 1U, "CLOSED then OPEN 700 ms later: a long blink");
    drowsy_eye_closed(&m, 2000, true);
    drowsy_eye_opened(&m, 2650, true);
    CHECK(m.n_long == 1U, "closure cancelled because the body moved: not a blink");
    drowsy_eye_closed(&m, 3000, false);
    drowsy_eye_opened(&m, 9000, false);
    CHECK(m.n_micro == 0U, "closure from looking down too long: not a microsleep");
    drowsy_eye_closed(&m, 10000, true);
    drowsy_eye_opened(&m, 12000, false);
    CHECK(m.n_micro == 1U, "2 s closure: a microsleep");
    drowsy_eye_opened(&m, 13000, false);
    CHECK(m.n_micro == 1U, "a second OPEN does not count twice");
    memset(&m, 0xA5, sizeof(m));
    drowsy_init(&m, &CFG, 0);
    CHECK(!m.closure_open, "init: no closure open");
}

static void test_review_fixes(void)
{
    drowsy_monitor_t m;
    /* a due cue while the speaker is busy is not used up */
    drowsy_init(&m, &CFG, 0);
    drowsy_closure(&m, 1000, 2600);
    drowsy_frame(&m, 3000, true, true, true);
    drowsy_advice_t a = drowsy_update(&m, 3000, false);
    CHECK(a.level == 1 && a.cue == DROWSY_CUE_NONE, "level 1 while a closure runs: no cue yet");
    drowsy_frame(&m, 3100, true, true, false);
    CHECK(drowsy_update(&m, 3100, true).cue == DROWSY_CUE_L1, "next free moment: the cue comes");
    /* a time that goes backwards gives no second cue */
    CHECK(drowsy_update(&m, 3050, true).cue == DROWSY_CUE_NONE, "clock backwards: no second cue");
    /* the baseline is only taken in the first 15 minutes */
    drowsy_init(&m, &CFG, 0);
    feed(&m, 0, 600000, 0U, false);  /* 10 min, nothing usable */
    feed(&m, 600000, 960000, 30U, true);
    a = at(&m, 960000);
    CHECK(!m.base_valid && !m.perclos_off, "first usable window after 15 min: no baseline, PERCLOS not switched off");
    CHECK(a.level == 2 && (a.reasons & DROWSY_R_PERCLOS2), "30 % with no baseline: absolute thresholds, level 2");
    drowsy_init(&m, &CFG, 0);
    feed(&m, 0, 600000, 0U, false);
    feed(&m, 600000, 780000, 5U, true);
    at(&m, 780000);
    CHECK(m.base_valid && m.base_perclos < 0.06f, "first usable window at 13 min: baseline taken");
    /* uncount: a closure that became a look down is not a microsleep */
    drowsy_init(&m, &CFG, 0);
    drowsy_eye_closed(&m, 1000, true);
    drowsy_eye_uncount(&m);
    drowsy_eye_opened(&m, 9000, false);
    CHECK(m.n_micro == 0U, "uncounted closure: no microsleep");
}

static void test_yawns(void)
{
    drowsy_monitor_t m;
    drowsy_config_t c = CFG;
    c.yawn_l1_count = 0U;
    CHECK(!drowsy_config_valid(&c), "yawn count 0 invalid");
    drowsy_init(&m, &CFG, 0);
    drowsy_yawn(&m, 10000);
    drowsy_yawn(&m, 100000);
    drowsy_frame(&m, 200000, true, true, false);
    drowsy_advice_t a = at(&m, 200000);
    CHECK(a.yawn_count == 2U && a.level == 0, "2 yawns: no level");
    drowsy_yawn(&m, 300000);
    drowsy_frame(&m, 300100, true, true, false);
    a = at(&m, 300100);
    CHECK(a.level == 1 && a.reasons == DROWSY_R_YAWN && a.cue == DROWSY_CUE_YAWN, "3 yawns in 15 min: level 1, yawn message");
    a = at(&m, 10000 + 900000);
    CHECK(a.yawn_count == 2U && a.level == 0, "first yawn leaves the 15 min window");
    /* yawns plus an eye sign: the general message */
    drowsy_init(&m, &CFG, 0);
    drowsy_yawn(&m, 1000);
    drowsy_yawn(&m, 2000);
    drowsy_yawn(&m, 3000);
    drowsy_closure(&m, 4000, 5600);
    drowsy_frame(&m, 6000, true, true, false);
    a = at(&m, 6000);
    CHECK(a.level == 1 && a.cue == DROWSY_CUE_L1, "yawns and a microsleep: the general level-1 message");
    /* driving time and yawns: the yawn message */
    drowsy_init(&m, &CFG, 0);
    for (uint64_t t = 0; t <= 7200000; t += 1000) drowsy_frame(&m, t, true, true, false);
    drowsy_yawn(&m, 7100000);
    drowsy_yawn(&m, 7150000);
    drowsy_yawn(&m, 7190000);
    a = at(&m, 7200000);
    CHECK(a.cue == DROWSY_CUE_YAWN, "2 h and yawns: the yawn message");
    CHECK(strcmp(drowsy_cue_name(DROWSY_CUE_BREAK), "BREAK") == 0 && strcmp(drowsy_cue_name(DROWSY_CUE_YAWN), "YAWN") == 0,
          "cue names");
}

/* D-026: calibrating again during a trip must not wipe the signs of drowsiness */
static void test_recalibrated(void)
{
    drowsy_monitor_t m;
    drowsy_init(&m, &CFG, 0);
    feed(&m, 0, 200000, 2U, true);
    (void)at(&m, 200000);
    CHECK(m.base_valid && m.base_perclos < 0.05f, "baseline of the first window");
    drowsy_closure(&m, 210000, 212000);
    drowsy_closure(&m, 220000, 222000);
    feed(&m, 200000, 230000, 2U, true);
    CHECK(at(&m, 230000).level == 2, "two microsleeps: level 2");
    drowsy_eye_closed(&m, 231000, true); /* a closure is running when the button is held */
    drowsy_recalibrated(&m, 240000);
    drowsy_eye_opened(&m, 260000, false);
    drowsy_advice_t a = at(&m, 260000);
    CHECK(a.level == 2 && a.micro_count == 2U, "still level 2, and the calibration is not a microsleep");
    CHECK(a.drive_ms == 260000U && m.rests == 0U, "driving time goes on");
    CHECK(a.perclos < 0.0f && !m.base_valid, "PERCLOS starts again");
    feed(&m, 240000, 400000, 10U, true);
    CHECK(at(&m, 400000).perclos < 0.0f, "not from part of a window (160 s of 180 s)");
    feed(&m, 400000, 425000, 10U, true);
    a = at(&m, 425000);
    CHECK(a.perclos > 0.08f && a.perclos < 0.12f && m.base_valid && m.base_perclos > 0.08f,
          "a full window after it: new baseline, still within the first 15 min");
    /* microsleeps are forgotten after their window, the level 2 of this trip is not */
    feed(&m, 425000, 1300000, 10U, true);
    a = at(&m, 1300000);
    CHECK(a.level == 1 && (a.reasons & DROWSY_R_LATCH), "level 2 before the calibration stays latched");

    /* later than 15 min: no new baseline from a driver who may be drowsy already, absolute limits */
    drowsy_init(&m, &CFG, 0);
    feed(&m, 0, 200000, 14U, true);
    (void)at(&m, 200000);
    feed(&m, 200000, 1000000, 14U, true);
    CHECK(at(&m, 1000000).level == 0, "14 % is normal for this driver");
    drowsy_recalibrated(&m, 1000000);
    feed(&m, 1000000, 1185000, 14U, true);
    a = at(&m, 1185000);
    CHECK(!m.base_valid && a.level == 1 && (a.reasons & DROWSY_R_PERCLOS1), "after 15 min: absolute threshold");
    /* a real rest still starts a new trip */
    drowsy_frame(&m, 1185000 + 900000, true, true, false);
    CHECK(m.rests == 1U && at(&m, 1185000 + 900100).drive_ms == 100U, "15 min without a face: new trip");
}

static void test_order(void)
{
    drowsy_monitor_t m;
    drowsy_init(&m, &CFG, 10000);
    drowsy_frame(&m, 12000, true, true, true);
    drowsy_frame(&m, 11000, true, true, true); /* older second: ignored */
    CHECK(m.buckets[12U % 180U].valid == 1U && m.buckets[11U % 180U].valid == 0U, "a frame from the past is ignored");
}

int main(void)
{
    test_config();
    test_init();
    test_perclos();
    test_baseline();
    test_coverage_and_away();
    test_closures();
    test_rest_and_drive();
    test_cues();
    test_eye_events();
    test_review_fixes();
    test_yawns();
    test_recalibrated();
    test_order();
    printf("DROWSY_MONITOR_TESTS %s failures=%d\n", s_fail ? "FAIL" : "PASS", s_fail);
    return s_fail ? 1 : 0;
}
