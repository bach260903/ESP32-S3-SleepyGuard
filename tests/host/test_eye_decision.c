/* Feature 004 T002: host tests for components/eye_decision. */
#include <stdio.h>
#include <string.h>

#include "eye_decision.h"

static int s_fail = 0;
#define CHECK(cond, msg)                                                   \
    do {                                                                   \
        if (!(cond)) {                                                     \
            printf("FAIL %s (line %d)\n", msg, __LINE__);                  \
            s_fail++;                                                      \
        }                                                                  \
    } while (0)

static const eye_decision_config_t CFG = {0.80f, 0.10f, 2000U, 5U, 1000U, 700U, 5000U}; /* bringup_config.h */

static eye_out_t eyes(eye_decision_t *d, float p, uint64_t t)
{
    const eye_frame_t f = {false, true, true, p, false};
    return eye_decision_frame(d, &f, t);
}

static eye_out_t away(eye_decision_t *d, float p, uint64_t t)
{
    const eye_frame_t f = {false, true, true, p, true};
    return eye_decision_frame(d, &f, t);
}

static eye_out_t noface(eye_decision_t *d, uint64_t t)
{
    const eye_frame_t f = {false, false, false, 0.0f, false};
    return eye_decision_frame(d, &f, t);
}

static eye_out_t broken(eye_decision_t *d, uint64_t t)
{
    const eye_frame_t f = {true, true, true, 0.99f, false};
    return eye_decision_frame(d, &f, t);
}

static void test_threshold(void)
{
    CHECK(eye_decision_config_valid(&CFG), "default config valid");
    const eye_decision_config_t bad = {0.80f, 0.90f, 2000U, 5U, 1000U, 700U, 5000U};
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
    const eye_frame_t unreadable = {false, true, false, 0.0f, false};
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

/* D-034: the levels follow the driver while the watch goes on */
static void test_adjust(void)
{
    eye_decision_t d;
    eye_decision_init(&d, &CFG, 0);
    CHECK(eye_decision_adjust(&d, 0.57f, 0.10f), "levels accepted before anything was seen");
    CHECK(eyes(&d, 0.05f, 100) == EYE_OUT_OPEN && eyes(&d, 0.90f, 200) == EYE_OUT_CLOSED, "0.57: closed at 0.90");
    CHECK(eye_decision_adjust(&d, 0.62f, 0.08f) && d.eye == EYE_STATE_CLOSED && eye_decision_closed_ms(&d, 1200) == 1000U,
          "the running closure goes on, from its own start");
    CHECK(eyes(&d, 0.90f, 1300) == EYE_OUT_NONE, "and is not reported again");
    CHECK(eyes(&d, 0.55f, 1400) == EYE_OUT_NONE && eyes(&d, 0.53f, 1500) == EYE_OUT_OPEN, "open below 0.62 - 0.08");
    away(&d, 0.95f, 1600);
    CHECK(d.holding && eye_decision_adjust(&d, 0.60f, 0.10f) && d.holding && d.hold_since_ms == 1600U, "a hold goes on too");
    CHECK(!eye_decision_adjust(&d, 0.05f, 0.10f) && d.config.closed_thr == 0.60f && !eye_decision_adjust(NULL, 0.5f, 0.1f),
          "levels that make no sense: refused");
}

static void test_posture_gate(void)
{
    eye_decision_t d;
    memset(&d, 0xA5, sizeof(d)); /* init must set every D-020 field */
    eye_decision_init(&d, &CFG, 42);
    CHECK(d.away_cancels == 0U && d.away_hold_expiries == 0U && !d.holding && !d.closed_no_cancel &&
              d.closed_since_ms == 42,
          "init clears the gate state");
    /* config: with the gate on, the hold must end, and only after the cancel window */
    const eye_decision_config_t no_hold = {0.80f, 0.10f, 2000U, 5U, 1000U, 700U, 0U};
    const eye_decision_config_t short_hold = {0.80f, 0.10f, 2000U, 5U, 1000U, 700U, 700U};
    const eye_decision_config_t off = {0.80f, 0.10f, 2000U, 5U, 1000U, 0U, 0U};
    CHECK(!eye_decision_config_valid(&no_hold), "gate on without a hold limit: invalid (no endless suppression)");
    CHECK(!eye_decision_config_valid(&short_hold), "hold limit not above the cancel window: invalid");
    CHECK(eye_decision_config_valid(&off), "gate off (cancel 0) needs no hold limit");

    /* a phone glance: eyes that look closed in the away posture are held back, then open again */
    eye_decision_init(&d, &CFG, 0);
    CHECK(eyes(&d, 0.05f, 100) == EYE_OUT_OPEN, "open at the driving posture");
    CHECK(away(&d, 0.95f, 200) == EYE_OUT_NONE && d.holding && d.hold_since_ms == 200, "away + p 0.95: held, no CLOSED");
    CHECK(away(&d, 0.95f, 3000) == EYE_OUT_NONE && d.eye == EYE_STATE_OPEN, "state stays OPEN while held");
    CHECK(away(&d, 0.05f, 3100) == EYE_OUT_NONE && !d.holding, "open reading while away: hold ends, nothing to send");
    CHECK(eyes(&d, 0.95f, 3200) == EYE_OUT_CLOSED && d.closed_since_ms == 3200,
          "back at the posture with the eyes closed: a closure starts now");

    /* the hold is limited: after 5000 ms of closed-looking eyes the closure starts and stays */
    eye_decision_init(&d, &CFG, 0);
    eyes(&d, 0.05f, 100);
    away(&d, 0.95f, 200);
    CHECK(away(&d, 0.95f, 5199) == EYE_OUT_NONE, "4999 ms held: no CLOSED yet");
    CHECK(away(&d, 0.95f, 5200) == EYE_OUT_CLOSED && d.closed_since_ms == 5200 && d.away_hold_expiries == 1U,
          "5000 ms held: the hold runs out, CLOSED");
    CHECK(away(&d, 0.95f, 5300) == EYE_OUT_NONE && d.eye == EYE_STATE_CLOSED, "that closure is not cancelled by the posture");
    CHECK(away(&d, 0.75f, 5400) == EYE_OUT_NONE && d.eye == EYE_STATE_CLOSED, "hysteresis band (0.70-0.80): still closed");
    CHECK(away(&d, 0.05f, 5500) == EYE_OUT_OPEN && !d.closed_no_cancel, "eyes open while away: OPEN is always sent");

    /* the eyes lower first, then the body moves: the young closure is cancelled into the hold */
    eye_decision_init(&d, &CFG, 0);
    eyes(&d, 0.05f, 100);
    CHECK(eyes(&d, 0.95f, 1000) == EYE_OUT_CLOSED, "closure starts at the posture");
    CHECK(away(&d, 0.95f, 1135) == EYE_OUT_OPEN && d.away_cancels == 1U && d.holding && d.hold_since_ms == 1000,
          "body moves 135 ms later: cancelled (OPEN), the hold starts at the closure");
    CHECK(away(&d, 0.95f, 5999) == EYE_OUT_NONE, "held until 5000 ms after the closure started");
    CHECK(away(&d, 0.95f, 6000) == EYE_OUT_CLOSED, "then CLOSED");

    /* the cancel window ends at 700 ms: eyes closed before the head moved keep counting */
    eye_decision_init(&d, &CFG, 0);
    eyes(&d, 0.05f, 100);
    eyes(&d, 0.95f, 1000);
    CHECK(away(&d, 0.95f, 1699) == EYE_OUT_OPEN, "699 ms: still cancelled");
    eye_decision_init(&d, &CFG, 0);
    eyes(&d, 0.05f, 100);
    eyes(&d, 0.95f, 1000);
    CHECK(away(&d, 0.95f, 1700) == EYE_OUT_NONE && d.eye == EYE_STATE_CLOSED, "700 ms: the closure keeps counting");
    CHECK(away(&d, 0.95f, 9000) == EYE_OUT_NONE && d.eye == EYE_STATE_CLOSED, "still counting later while away");
    CHECK(away(&d, 0.05f, 9100) == EYE_OUT_OPEN, "eyes open: OPEN");

    /* a frame at the posture in the middle of a look does not restart the hold */
    eye_decision_init(&d, &CFG, 0);
    eyes(&d, 0.05f, 100);
    away(&d, 0.95f, 200);
    away(&d, 0.95f, 2000);
    CHECK(eyes(&d, 0.95f, 2100) == EYE_OUT_CLOSED, "posture flicker with closed-looking eyes: a closure starts");
    CHECK(away(&d, 0.95f, 2200) == EYE_OUT_OPEN && d.hold_since_ms == 200, "away again: cancelled, hold still from 200");
    CHECK(away(&d, 0.95f, 5199) == EYE_OUT_NONE && away(&d, 0.95f, 5200) == EYE_OUT_CLOSED,
          "the hold runs out 5000 ms after 200, not after 2100");

    /* a young closure when the eyes have already looked closed for the whole hold: kept */
    eye_decision_init(&d, &CFG, 0);
    eyes(&d, 0.05f, 100);
    away(&d, 0.95f, 200);
    away(&d, 0.95f, 5000);
    CHECK(eyes(&d, 0.95f, 5100) == EYE_OUT_CLOSED, "flicker at 4900 ms held: closure starts");
    CHECK(away(&d, 0.95f, 5250) == EYE_OUT_NONE && d.eye == EYE_STATE_CLOSED && d.closed_no_cancel &&
              d.away_hold_expiries == 1U,
          "away 150 ms later, 5050 ms since the eyes last read open: not cancelled");

    /* an open reading at the posture ends the hold too; the next look starts a fresh one */
    eye_decision_init(&d, &CFG, 0);
    eyes(&d, 0.05f, 100);
    away(&d, 0.95f, 200);
    away(&d, 0.95f, 3000);
    CHECK(eyes(&d, 0.05f, 3100) == EYE_OUT_NONE && !d.holding, "open at the posture: hold ends");
    CHECK(away(&d, 0.95f, 3200) == EYE_OUT_NONE && d.hold_since_ms == 3200, "new look: fresh hold");
    CHECK(away(&d, 0.95f, 8199) == EYE_OUT_NONE && away(&d, 0.95f, 8200) == EYE_OUT_CLOSED, "runs out 5000 ms after 3200");

    /* NO_FACE keeps the hold: a face that comes back with the eyes still closed is not a fresh start */
    eye_decision_init(&d, &CFG, 0);
    eyes(&d, 0.05f, 100);
    away(&d, 0.95f, 200);
    CHECK(noface(&d, 2199) == EYE_OUT_NONE && d.holding, "face missing 1999 ms: hold kept");
    CHECK(noface(&d, 2200) == EYE_OUT_NO_FACE && d.holding, "NO_FACE: hold still kept");
    CHECK(noface(&d, 6000) == EYE_OUT_NONE, "no CLOSED while there is no face");
    CHECK(away(&d, 0.95f, 6100) == EYE_OUT_CLOSED && d.closed_no_cancel, "face back closed-looking: hold from 200 has run out");
    /* review case: 4.9 s closed-looking away, 2.1 s without a face, again and again: the hold runs out */
    eye_decision_init(&d, &CFG, 0);
    eyes(&d, 0.05f, 0);
    for (uint64_t t = 100; t < 4900; t += 66) away(&d, 0.95f, t);
    eye_out_t o = EYE_OUT_NONE;
    for (uint64_t t = 4900; t < 7000 && o != EYE_OUT_CLOSED; t += 66) o = noface(&d, t);
    CHECK(o == EYE_OUT_CLOSED, "short face gap after 4.8 s held: the hold runs out during the gap");
    /* a long absence forgets the hold */
    eye_decision_init(&d, &CFG, 0);
    eyes(&d, 0.05f, 100);
    away(&d, 0.95f, 200);
    noface(&d, 1000);
    noface(&d, 2200);
    CHECK(noface(&d, 200 + 60000) == EYE_OUT_NONE && !d.holding, "face gone 60 s: hold forgotten");
    CHECK(away(&d, 0.95f, 61000) == EYE_OUT_NONE && d.holding && d.hold_since_ms == 61000, "returning driver: fresh hold");
    /* review case: a cancelled closure followed by readings in the hysteresis band still runs out */
    eye_decision_init(&d, &CFG, 0);
    eyes(&d, 0.05f, 0);
    CHECK(eyes(&d, 0.90f, 100) == EYE_OUT_CLOSED && away(&d, 0.75f, 166) == EYE_OUT_OPEN, "closure cancelled by the posture");
    o = EYE_OUT_NONE;
    uint64_t when = 0;
    for (uint64_t t = 232; t < 120000 && o != EYE_OUT_CLOSED; t += 66) { o = away(&d, 0.75f, t); when = t; }
    CHECK(o == EYE_OUT_CLOSED && when >= 5100 && when < 5166, "band readings while away: CLOSED when the hold runs out");
    /* review case: eyes unreadable while away still run the hold out */
    eye_decision_init(&d, &CFG, 0);
    eyes(&d, 0.05f, 0);
    away(&d, 0.92f, 100);
    const eye_frame_t unread = {false, true, false, 0.0f, true};
    o = EYE_OUT_NONE;
    for (uint64_t t = 166; t < 120000 && o != EYE_OUT_CLOSED; t += 66) { o = eye_decision_frame(&d, &unread, t); when = t; }
    CHECK(o == EYE_OUT_CLOSED && when >= 5100 && when < 5166, "eyes unreadable while held: CLOSED when the hold runs out");
    /* posture back to normal with the eyes still not open after the hold: a closure that is not cancelled */
    eye_decision_init(&d, &CFG, 0);
    eyes(&d, 0.05f, 0);
    away(&d, 0.95f, 100);
    CHECK(eyes(&d, 0.75f, 5200) == EYE_OUT_CLOSED && d.closed_no_cancel, "band reading at the posture after the hold: CLOSED");
    CHECK(away(&d, 0.95f, 5300) == EYE_OUT_NONE && d.eye == EYE_STATE_CLOSED, "and away again does not cancel it");
    /* review case: a blink that ends with an open reading on an away frame is a plain OPEN, not a cancel */
    eye_decision_init(&d, &CFG, 0);
    eyes(&d, 0.05f, 0);
    eyes(&d, 0.95f, 1000);
    CHECK(away(&d, 0.05f, 1660) == EYE_OUT_OPEN && d.away_cancels == 0U && !d.holding, "open on an away frame: OPEN, no cancel, no hold");

    /* a new threshold ends the hold */
    eye_decision_init(&d, &CFG, 0);
    eyes(&d, 0.05f, 100);
    away(&d, 0.95f, 200);
    CHECK(eye_decision_set_threshold(&d, 0.30f) && !d.holding, "set_threshold: hold ends");

    /* unknown state + away: open is reported, closed-looking is held */
    eye_decision_init(&d, &CFG, 0);
    CHECK(away(&d, 0.95f, 100) == EYE_OUT_NONE && d.eye == EYE_STATE_UNKNOWN && d.holding,
          "unknown + away + closed-looking: held");
    CHECK(away(&d, 0.05f, 200) == EYE_OUT_OPEN, "unknown + away + open: OPEN");

    /* away frames still count as a face */
    eye_decision_init(&d, &CFG, 0);
    eyes(&d, 0.05f, 100);
    for (uint64_t t = 200; t < 6000; t += 100) away(&d, 0.05f, t);
    CHECK(d.face_seen_ms == 5900 && !d.no_face_sent, "a face away from the posture is still a face");

    /* gate off */
    eye_decision_init(&d, &off, 0);
    eyes(&d, 0.05f, 100);
    CHECK(away(&d, 0.95f, 200) == EYE_OUT_CLOSED, "away_cancel_ms 0: posture ignored");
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
    test_adjust();
    test_posture_gate();
    printf("EYE_DECISION_TESTS %s failures=%d\n", s_fail ? "FAIL" : "PASS", s_fail);
    return s_fail ? 1 : 0;
}
