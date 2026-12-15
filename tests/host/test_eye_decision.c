/* Feature 004 T002: host tests for components/eye_decision. */
#include <stdio.h>

#include "eye_decision.h"

static int s_fail = 0;
#define CHECK(cond, msg)                                                   \
    do {                                                                   \
        if (!(cond)) {                                                     \
            printf("FAIL %s (line %d)\n", msg, __LINE__);                  \
            s_fail++;                                                      \
        }                                                                  \
    } while (0)

static const eye_decision_config_t CFG = {0.80f, 0.10f, 2000U, 5U, 1000U};

static eye_out_t eyes(eye_decision_t *d, float p, uint64_t t)
{
    const eye_frame_t f = {false, true, true, p};
    return eye_decision_frame(d, &f, t);
}

static eye_out_t noface(eye_decision_t *d, uint64_t t)
{
    const eye_frame_t f = {false, false, false, 0.0f};
    return eye_decision_frame(d, &f, t);
}

static eye_out_t broken(eye_decision_t *d, uint64_t t)
{
    const eye_frame_t f = {true, true, true, 0.99f};
    return eye_decision_frame(d, &f, t);
}

static void test_threshold(void)
{
    CHECK(eye_decision_config_valid(&CFG), "default config valid");
    const eye_decision_config_t bad = {0.80f, 0.90f, 2000U, 5U, 1000U};
    CHECK(!eye_decision_config_valid(&bad), "hysteresis below the threshold");
    eye_decision_t d;
    eye_decision_init(&d, &CFG, 0);
    CHECK(eyes(&d, 0.10f, 100) == EYE_OUT_OPEN, "first open frame sends OPEN");
    CHECK(eyes(&d, 0.20f, 200) == EYE_OUT_NONE, "still open: nothing sent");
    CHECK(eyes(&d, 0.79f, 300) == EYE_OUT_NONE, "0.79 below threshold: nothing");
    CHECK(eyes(&d, 0.80f, 400) == EYE_OUT_CLOSED, "0.80 sends CLOSED");
    CHECK(eyes(&d, 0.95f, 500) == EYE_OUT_NONE, "still closed: nothing");
    CHECK(eyes(&d, 0.71f, 600) == EYE_OUT_NONE, "0.71 inside hysteresis: stays CLOSED");
    CHECK(eyes(&d, 0.69f, 700) == EYE_OUT_OPEN, "0.69 below 0.70: OPEN");
    CHECK(eyes(&d, 0.75f, 800) == EYE_OUT_NONE, "0.75 after OPEN: stays OPEN");
}

static void test_unknown_start(void)
{
    eye_decision_t d;
    eye_decision_init(&d, &CFG, 0);
    CHECK(eyes(&d, 0.75f, 100) == EYE_OUT_NONE, "ambiguous first frame: nothing sent");
    CHECK(eyes(&d, 0.90f, 200) == EYE_OUT_CLOSED, "then CLOSED");
    const eye_frame_t unreadable = {false, true, false, 0.0f};
    CHECK(eye_decision_frame(&d, &unreadable, 300) == EYE_OUT_NONE, "unreadable eyes: hold");
    CHECK(eyes(&d, 0.95f, 400) == EYE_OUT_NONE, "still CLOSED after the unreadable frame");
}

static void test_face_lost(void)
{
    eye_decision_t d;
    eye_decision_init(&d, &CFG, 0);
    eyes(&d, 0.10f, 100);
    CHECK(noface(&d, 1000) == EYE_OUT_NONE, "face missing 0.9 s: nothing");
    CHECK(noface(&d, 2099) == EYE_OUT_NONE, "face missing 1.999 s: nothing");
    CHECK(noface(&d, 2100) == EYE_OUT_NO_FACE, "face missing 2 s: NO_FACE");
    CHECK(noface(&d, 3000) == EYE_OUT_NONE, "NO_FACE sent once");
    CHECK(eyes(&d, 0.10f, 3500) == EYE_OUT_OPEN, "face back open: OPEN sent again");
    noface(&d, 4000);
    CHECK(eyes(&d, 0.10f, 5000) == EYE_OUT_NONE, "short loss (1.5 s) keeps OPEN, nothing sent");
    /* no face at all from boot */
    eye_decision_init(&d, &CFG, 0);
    CHECK(noface(&d, 1999) == EYE_OUT_NONE && noface(&d, 2000) == EYE_OUT_NO_FACE, "no face from boot: NO_FACE at 2 s");
    CHECK(eyes(&d, 0.95f, 2500) == EYE_OUT_CLOSED, "face back closed: CLOSED");
}

static void test_garbled(void)
{
    eye_decision_t d;
    eye_decision_init(&d, &CFG, 0);
    eyes(&d, 0.10f, 100);
    for (int i = 0; i < 4; i++) {
        CHECK(broken(&d, 200 + i * 50) == EYE_OUT_NONE, "1-4 broken frames: ignored, nothing sent");
    }
    CHECK(eyes(&d, 0.10f, 450) == EYE_OUT_NONE, "a clean frame resets the run");
    eye_out_t last = EYE_OUT_NONE;
    for (int i = 0; i < 5; i++) last = broken(&d, 500 + i * 50);
    CHECK(last == EYE_OUT_FAULT_GARBLED, "5 consecutive broken frames: FAULT_GARBLED");
    CHECK(broken(&d, 800) == EYE_OUT_NONE, "fault sent once");
    CHECK(eyes(&d, 0.95f, 900) == EYE_OUT_NONE, "during the fault no eye decisions");
    CHECK(eyes(&d, 0.95f, 1899) == EYE_OUT_NONE, "clean 0.999 s: still fault");
    CHECK(eyes(&d, 0.95f, 1900) == EYE_OUT_RECOVERED, "clean 1 s: RECOVERED");
    CHECK(eyes(&d, 0.95f, 1950) == EYE_OUT_CLOSED, "eye state starts fresh after recovery");
    /* a broken frame during the clean period restarts it */
    eye_decision_init(&d, &CFG, 0);
    for (int i = 0; i < 5; i++) broken(&d, 100 + i * 10);
    eyes(&d, 0.1f, 200);
    broken(&d, 900);
    CHECK(eyes(&d, 0.1f, 1250) == EYE_OUT_NONE, "clean period restarted by a broken frame");
    CHECK(eyes(&d, 0.1f, 2249) == EYE_OUT_NONE, "clean 0.999 s after the restart: still fault");
    CHECK(eyes(&d, 0.1f, 2250) == EYE_OUT_RECOVERED, "recovered 1 s after the clean run restarted");
}

static void test_set_threshold(void)
{
    eye_decision_t d;
    eye_decision_init(&d, &CFG, 0);
    CHECK(eyes(&d, 0.75f, 100) == EYE_OUT_NONE, "0.75 with 0.80: inside the band, no state yet");
    CHECK(eyes(&d, 0.05f, 150) == EYE_OUT_OPEN, "OPEN before calibration");
    CHECK(eye_decision_set_threshold(&d, 0.22f), "calibrated threshold 0.22 accepted");
    CHECK(d.config.closed_thr == 0.22f && d.config.hyst == 0.10f, "only the threshold changes");
    CHECK(eyes(&d, 0.05f, 200) == EYE_OUT_OPEN, "fresh state: the next open frame sends OPEN again");
    CHECK(eyes(&d, 0.30f, 250) == EYE_OUT_CLOSED, "0.30 >= 0.22: CLOSED");
    CHECK(eyes(&d, 0.15f, 300) == EYE_OUT_NONE, "0.15 inside the band (0.12..0.22): stays CLOSED");
    CHECK(eyes(&d, 0.11f, 350) == EYE_OUT_OPEN, "0.11 < 0.12: OPEN");
    CHECK(!eye_decision_set_threshold(&d, 0.05f) && d.config.closed_thr == 0.22f, "below the hysteresis: refused");
    /* a garbled-frame fault survives the threshold change */
    for (int i = 0; i < 5; i++) broken(&d, 400 + i * 10);
    CHECK(d.garbled_fault && eye_decision_set_threshold(&d, 0.5f) && d.garbled_fault, "fault kept");
    CHECK(eyes(&d, 0.1f, 500) == EYE_OUT_NONE && eyes(&d, 0.1f, 1500) == EYE_OUT_RECOVERED, "recovery still reported");
}

static void test_time(void)
{
    eye_decision_t d;
    eye_decision_init(&d, &CFG, 1000);
    eyes(&d, 0.1f, 1100);
    CHECK(eyes(&d, 0.95f, 1050) == EYE_OUT_NONE, "frame from the past ignored");
    CHECK(d.eye == EYE_STATE_OPEN, "state unchanged by the old frame");
}

int main(void)
{
    test_threshold();
    test_unknown_start();
    test_face_lost();
    test_garbled();
    test_time();
    test_set_threshold();
    printf("EYE_DECISION_TESTS %s failures=%d\n", s_fail ? "FAIL" : "PASS", s_fail);
    return s_fail ? 1 : 0;
}
