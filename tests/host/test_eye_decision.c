/* Feature 004 T002: host tests for components/eye_decision. */
#include <stdio.h>
#include <stdlib.h>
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

static const eye_decision_config_t CFG = {0.80f, 0.10f, 2000U, 5U, 1000U, 700U, 5000U, 0.0f, 0U, 0U, 0U}; /* bringup_config.h, without D-035 */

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
    const eye_decision_config_t bad = {0.80f, 0.90f, 2000U, 5U, 1000U, 700U, 5000U, 0.0f, 0U, 0U, 0U};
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
    CHECK(eye_decision_set_levels(&d, 0.22f, 0.10f, 0.22f), "calibrated threshold 0.22 accepted");
    CHECK(d.config.closed_thr == 0.22f && d.config.hyst == 0.10f, "only the threshold changes");
    CHECK(eyes(&d, 0.05f, 200) == EYE_OUT_OPEN, "fresh state: the next open frame sends OPEN again");
    CHECK(eyes(&d, 0.30f, 250) == EYE_OUT_CLOSED, "0.30 >= 0.22: CLOSED");
    CHECK(eyes(&d, 0.15f, 300) == EYE_OUT_NONE, "0.15 inside the band (0.12..0.22): stays CLOSED");
    CHECK(eyes(&d, 0.11f, 350) == EYE_OUT_OPEN, "0.11 < 0.12: OPEN");
    CHECK(!eye_decision_set_levels(&d, 0.05f, 0.10f, 0.05f) && d.config.closed_thr == 0.22f, "below the hysteresis: refused");
    /* a garbled-frame fault survives the threshold change */
    for (int i = 0; i < 5; i++) broken(&d, 400 + i * 10);
    CHECK(d.garbled_fault && eye_decision_set_levels(&d, 0.5f, 0.10f, 0.5f) && d.garbled_fault, "fault kept");
    CHECK(eyes(&d, 0.1f, 500) == EYE_OUT_NONE && eyes(&d, 0.1f, 1500) == EYE_OUT_RECOVERED, "recovery still reported");
}

/* D-034: the levels follow the driver while the watch goes on */
static void test_adjust(void)
{
    eye_decision_t d;
    eye_decision_init(&d, &CFG, 0);
    CHECK(eye_decision_adjust(&d, 0.57f, 0.10f, 0.57f), "levels accepted before anything was seen");
    CHECK(eyes(&d, 0.05f, 100) == EYE_OUT_OPEN && eyes(&d, 0.90f, 200) == EYE_OUT_CLOSED, "0.57: closed at 0.90");
    CHECK(eye_decision_adjust(&d, 0.62f, 0.08f, 0.62f) && d.eye == EYE_STATE_CLOSED && eye_decision_closed_ms(&d, 1200) == 1000U,
          "the running closure goes on, from its own start");
    CHECK(eyes(&d, 0.90f, 1300) == EYE_OUT_NONE, "and is not reported again");
    CHECK(eyes(&d, 0.55f, 1400) == EYE_OUT_NONE && eyes(&d, 0.53f, 1500) == EYE_OUT_OPEN, "open below 0.62 - 0.08");
    away(&d, 0.95f, 1600);
    CHECK(d.holding && eye_decision_adjust(&d, 0.60f, 0.10f, 0.60f) && d.holding && d.looks_since_ms == 1600U, "a hold goes on too");
    CHECK(!eye_decision_adjust(&d, 0.05f, 0.10f, 0.05f) && d.config.closed_thr == 0.60f && !eye_decision_adjust(NULL, 0.5f, 0.1f, 0.5f),
          "levels that make no sense: refused");
}

static void test_posture_gate(void)
{
    eye_decision_t d;
    memset(&d, 0xA5, sizeof(d)); /* init must set every D-020 field */
    eye_decision_init(&d, &CFG, 42);
    CHECK(d.cancels == 0U && d.away_hold_expiries == 0U && !d.holding && !d.closed_no_cancel &&
              d.closed_since_ms == 42,
          "init clears the gate state");
    /* config: with the gate on, the hold must end, and only after the cancel window */
    const eye_decision_config_t no_hold = {0.80f, 0.10f, 2000U, 5U, 1000U, 700U, 0U, 0.0f, 0U, 0U, 0U};
    const eye_decision_config_t short_hold = {0.80f, 0.10f, 2000U, 5U, 1000U, 700U, 700U, 0.0f, 0U, 0U, 0U};
    const eye_decision_config_t off = {0.80f, 0.10f, 2000U, 5U, 1000U, 0U, 0U, 0.0f, 0U, 0U, 0U};
    CHECK(!eye_decision_config_valid(&no_hold), "gate on without a hold limit: invalid (no endless suppression)");
    CHECK(!eye_decision_config_valid(&short_hold), "hold limit not above the cancel window: invalid");
    CHECK(eye_decision_config_valid(&off), "gate off (cancel 0) needs no hold limit");

    /* a phone glance: eyes that look closed in the away posture are held back, then open again */
    eye_decision_init(&d, &CFG, 0);
    CHECK(eyes(&d, 0.05f, 100) == EYE_OUT_OPEN, "open at the driving posture");
    CHECK(away(&d, 0.95f, 200) == EYE_OUT_NONE && d.holding && d.looks_since_ms == 200, "away + p 0.95: held, no CLOSED");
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
    CHECK(away(&d, 0.05f, 5500) == EYE_OUT_OPEN && !d.looks_closed, "eyes open while away: OPEN is always sent");

    /* the eyes lower first, then the body moves: the young closure is cancelled into the hold */
    eye_decision_init(&d, &CFG, 0);
    eyes(&d, 0.05f, 100);
    CHECK(eyes(&d, 0.95f, 1000) == EYE_OUT_CLOSED, "closure starts at the posture");
    CHECK(away(&d, 0.95f, 1135) == EYE_OUT_OPEN && d.cancels == 1U && d.holding && d.looks_since_ms == 1000,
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
    CHECK(away(&d, 0.95f, 2200) == EYE_OUT_OPEN && d.looks_since_ms == 200, "away again: cancelled, hold still from 200");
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
    CHECK(away(&d, 0.95f, 3200) == EYE_OUT_NONE && d.looks_since_ms == 3200, "new look: fresh hold");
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
    CHECK(away(&d, 0.95f, 61000) == EYE_OUT_NONE && d.holding && d.looks_since_ms == 61000, "returning driver: fresh hold");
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
    CHECK(away(&d, 0.05f, 1660) == EYE_OUT_OPEN && d.cancels == 0U && !d.holding, "open on an away frame: OPEN, no cancel, no hold");

    /* a new threshold ends the hold */
    eye_decision_init(&d, &CFG, 0);
    eyes(&d, 0.05f, 100);
    away(&d, 0.95f, 200);
    CHECK(eye_decision_set_levels(&d, 0.30f, 0.10f, 0.30f) && !d.holding, "set_threshold: hold ends");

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

/* D-035: 0.60 looks closed, 0.80 in the mean of the last second is sure, 2.5 s in doubt count too, 1.5 s is the alarm */
static const eye_decision_config_t DOUBT = {0.60f, 0.10f, 2000U, 5U, 1000U, 700U, 5000U, 0.80f, 1000U, 2500U, 1500U};
#define STEP 70U /* 14 pictures a second */

/* p from *t on for ms; the first observation that is sent and its time (0: none) */
static eye_out_t hold(eye_decision_t *d, float p, uint32_t ms, uint64_t *t, uint64_t *when, bool is_away)
{
    eye_out_t first = EYE_OUT_NONE;
    *when = 0U;
    for (const uint64_t end = *t + ms; *t < end; *t += STEP) {
        const eye_out_t out = is_away ? away(d, p, *t) : eyes(d, p, *t);
        if (out != EYE_OUT_NONE && first == EYE_OUT_NONE) {
            first = out;
            *when = *t;
        }
    }
    return first;
}

static uint64_t awake(eye_decision_t *d)
{
    eye_decision_init(d, &DOUBT, 0);
    uint64_t t = 1000U, w;
    CHECK(hold(d, 0.10f, 500, &t, &w, false) == EYE_OUT_OPEN, "awake: OPEN");
    return t;
}

static void test_doubt(void)
{
    eye_decision_config_t bad = DOUBT;
    CHECK(eye_decision_config_valid(&bad), "config with doubts valid");
    bad.sure_thr = 0.59f;
    CHECK(!eye_decision_config_valid(&bad), "the sure level is not below the threshold");
    bad.doubt_hold_ms = 0U;
    CHECK(eye_decision_config_valid(&bad), "without doubts the sure level does not matter");
    bad = DOUBT;
    bad.sure_mean_ms = 0U;
    CHECK(!eye_decision_config_valid(&bad), "a mean over nothing");

    eye_decision_t d;
    uint64_t w, t = awake(&d);
    CHECK(eyes(&d, 0.95f, t) == EYE_OUT_CLOSED, "closed eyes: at once");
    t += STEP;
    (void)hold(&d, 0.95f, 700, &t, &w, false);
    CHECK(hold(&d, 0.55f, 200, &t, &w, false) == EYE_OUT_NONE && d.cancels == 0U, "a few lower readings: still sure in the mean");

    /* the lids come down over two pictures */
    t = awake(&d);
    CHECK(eyes(&d, 0.66f, t) == EYE_OUT_NONE && d.eye == EYE_STATE_OPEN, "0.66: not surely closed");
    CHECK(eyes(&d, 0.95f, t + STEP) == EYE_OUT_CLOSED && !d.closed_no_cancel, "0.66 and 0.95: sure with the second picture");
    t += 2U * STEP;
    (void)hold(&d, 0.95f, 2000, &t, &w, false);
    (void)eyes(&d, 0.10f, t);
    CHECK(eyes(&d, 0.66f, t + STEP) == EYE_OUT_NONE && eyes(&d, 0.95f, t + 2U * STEP) == EYE_OUT_CLOSED,
          "the next closure too: the mean begins with it");

    /* in doubt all the time */
    t = awake(&d);
    uint64_t t0 = t;
    CHECK(hold(&d, 0.72f, 4000, &t, &w, false) == EYE_OUT_CLOSED && w - t0 >= 2500U && w - t0 < 2500U + STEP,
          "0.72: in doubt for 2.5 s, then it counts");
    CHECK(d.closed_no_cancel && d.eye == EYE_STATE_CLOSED && d.cancels == 0U, "and is not taken back");
    CHECK(eye_decision_looks_closed_ms(&d, w) == w - t0 && eye_decision_closed_ms(&d, w + 100U) == 100U, "both times");
    CHECK(eyes(&d, 0.45f, t) == EYE_OUT_OPEN, "until the eyes open");
    CHECK(eye_decision_looks_closed_ms(&d, t + 100U) == 0U && eye_decision_closed_ms(&d, t + 100U) == 0U, "over");
    /* the head sinks right after that: the eyes looked closed long before (D-020) */
    t = awake(&d);
    CHECK(hold(&d, 0.72f, 2590, &t, &w, false) == EYE_OUT_CLOSED, "in doubt for 2.5 s: CLOSED");
    CHECK(hold(&d, 0.72f, 1400, &t, &w, true) == EYE_OUT_NONE && d.eye == EYE_STATE_CLOSED, "then the head sinks: it goes on");
    /* a look down at a phone while the posture flickers for one picture */
    t = awake(&d);
    t0 = t;
    (void)hold(&d, 0.72f, 3010, &t, &w, true);
    CHECK(eyes(&d, 0.72f, t) == EYE_OUT_CLOSED && !d.closed_no_cancel, "3 s down, one picture in the driving posture");
    t += STEP;
    CHECK(away(&d, 0.72f, t) == EYE_OUT_OPEN && d.cancels == 1U && d.holding, "down again: held back again");
    t += STEP;
    CHECK(hold(&d, 0.72f, 4000, &t, &w, true) == EYE_OUT_CLOSED && w - t0 >= 5000U && w - t0 < 5000U + STEP, "5 s since the look began");

    /* only an open reading ends a doubt, and the next one starts afresh */
    t = awake(&d);
    t0 = t;
    (void)hold(&d, 0.72f, 1400, &t, &w, false);
    CHECK(hold(&d, 0.55f, 700, &t, &w, false) == EYE_OUT_NONE && d.looks_closed, "in the hysteresis band the doubt goes on");
    CHECK(hold(&d, 0.55f, 700, &t, &w, false) == EYE_OUT_CLOSED && w - t0 < 2500U + STEP, "and runs out there too");
    t = awake(&d);
    CHECK(hold(&d, 0.72f, 2400, &t, &w, false) == EYE_OUT_NONE, "2.4 s in doubt: nothing");
    CHECK(eyes(&d, 0.49f, t) == EYE_OUT_NONE && !d.looks_closed, "one open picture");
    t += STEP;
    CHECK(hold(&d, 0.72f, 2400, &t, &w, false) == EYE_OUT_NONE, "2.4 s in doubt again: nothing");

    /* it begins like closed eyes, but it is not */
    t = awake(&d);
    t0 = t;
    CHECK(hold(&d, 0.90f, 210, &t, &w, false) == EYE_OUT_CLOSED && w == t0, "sure at first");
    CHECK(hold(&d, 0.65f, 1200, &t, &w, false) == EYE_OUT_OPEN && w - t0 < 700U && d.cancels == 1U,
          "then back into doubt, before the first beep");
    CHECK(hold(&d, 0.65f, 3000, &t, &w, false) == EYE_OUT_CLOSED && w - t0 >= 2500U && w - t0 < 2500U + STEP,
          "the doubt has lasted since the beginning");

    /* the readings of the last second count, not the whole doubt */
    t = awake(&d);
    t0 = t;
    (void)hold(&d, 0.65f, 1050, &t, &w, false);
    CHECK(hold(&d, 0.95f, 2000, &t, &w, false) == EYE_OUT_CLOSED && w - t0 > 1500U && w - t0 < 1900U && !d.closed_no_cancel,
          "half-open for a second, then closed: sure after about 0.7 s more");

    /* an alarm that sounds is not taken back */
    t = awake(&d);
    (void)hold(&d, 0.95f, 1540, &t, &w, false);
    CHECK(hold(&d, 0.62f, 3000, &t, &w, false) == EYE_OUT_NONE && d.eye == EYE_STATE_CLOSED, "closed for 1.5 s: it stays");
    t = awake(&d);
    (void)hold(&d, 0.95f, 1000, &t, &w, false);
    CHECK(hold(&d, 0.52f, 1000, &t, &w, false) == EYE_OUT_OPEN && d.eye == EYE_STATE_OPEN, "not yet: back into doubt");

    /* the first picture of somebody */
    eye_decision_init(&d, &DOUBT, 0);
    CHECK(eyes(&d, 0.72f, 1000) == EYE_OUT_OPEN, "somebody is there and not surely asleep: OPEN");
    t = 1000U + STEP;
    CHECK(hold(&d, 0.72f, 3000, &t, &w, false) == EYE_OUT_CLOSED && w >= 3500U && w < 3500U + STEP, "the doubt began with it");
    eye_decision_init(&d, &DOUBT, 0);
    CHECK(eyes(&d, 0.55f, 1000) == EYE_OUT_NONE && d.eye == EYE_STATE_UNKNOWN, "in the band without a state: wait");
    CHECK(eyes(&d, 0.95f, 1070) == EYE_OUT_CLOSED, "somebody asleep: CLOSED");

    /* pictures without a face or readable eyes */
    t = awake(&d);
    t0 = t;
    (void)hold(&d, 0.72f, 1400, &t, &w, false);
    for (; t < t0 + 2800U; t += STEP) noface(&d, t);
    CHECK(eyes(&d, 0.72f, t) == EYE_OUT_CLOSED, "a short gap does not stretch a doubt");
    t = awake(&d);
    (void)hold(&d, 0.72f, 1400, &t, &w, false);
    for (const uint64_t end = t + 63000U; t < end; t += STEP) noface(&d, t);
    CHECK(eyes(&d, 0.72f, t) == EYE_OUT_OPEN && d.looks_since_ms == t, "gone for a minute: the next driver starts afresh");
    t = awake(&d);
    (void)hold(&d, 0.72f, 700, &t, &w, false);
    const eye_frame_t dark = {false, true, false, 0.0f, false};
    for (const uint64_t end = t + 1050U; t < end; t += STEP) CHECK(eye_decision_frame(&d, &dark, t) == EYE_OUT_NONE, "eyes unreadable: nothing");
    CHECK(eyes(&d, 0.95f, t) == EYE_OUT_NONE && d.looks_mean < 0.80f, "a picture after a gap stands for 0.2 s at most");

    /* the driver looks down: one wait, not one for the doubt and one for the posture */
    t = awake(&d);
    t0 = t;
    (void)hold(&d, 0.72f, 2100, &t, &w, false);
    CHECK(hold(&d, 0.72f, 5000, &t, &w, true) == EYE_OUT_CLOSED && w - t0 >= 5000U && w - t0 < 5000U + STEP, "5 s since the eyes look closed");
    t = awake(&d);
    t0 = t;
    (void)hold(&d, 0.72f, 2100, &t, &w, true);
    CHECK(hold(&d, 0.72f, 2100, &t, &w, false) == EYE_OUT_CLOSED && w - t0 >= 2500U && w - t0 < 2500U + STEP,
          "head up again and still in doubt: 2.5 s since the eyes look closed");

    /* there a reading in the band alone is nothing, one of eyes that looked closed before belongs to that look */
    t = awake(&d);
    (void)hold(&d, 0.72f, 700, &t, &w, false);
    (void)eyes(&d, 0.10f, t);
    t += 6000U;
    CHECK(hold(&d, 0.55f, 6000, &t, &w, true) == EYE_OUT_NONE && !d.holding, "0.55 while looking down: open");
    t0 = t;
    (void)hold(&d, 0.72f, 700, &t, &w, false);
    CHECK(hold(&d, 0.55f, 5000, &t, &w, true) == EYE_OUT_CLOSED && w - t0 >= 5000U && w - t0 < 5000U + STEP, "looked closed before: held for 5 s");

    /* the levels move while the watch goes on */
    t = awake(&d);
    CHECK(!eye_decision_adjust(&d, 0.85f, 0.10f, 0.84f) && d.config.closed_thr == 0.60f && d.config.sure_thr == 0.80f,
          "a sure level below the threshold: refused, all of it");
    CHECK(eye_decision_adjust(&d, 0.85f, 0.10f, 0.90f) && d.config.sure_thr == 0.90f, "the one that goes with it is taken");
    CHECK(eyes(&d, 0.88f, t) == EYE_OUT_NONE && eyes(&d, 0.93f, t + STEP) == EYE_OUT_CLOSED, "0.88 is in doubt now, 0.905 in the mean not");
    t = awake(&d);
    (void)hold(&d, 0.72f, 2100, &t, &w, false);
    CHECK(eye_decision_set_levels(&d, 0.60f, 0.10f, 0.80f) && !d.looks_closed, "new levels after a calibration: afresh");

    /* D-028: with a small hysteresis one open picture is noise, in the mean and in a doubt too */
    eye_decision_config_t small = DOUBT;
    small.hyst = 0.03f;
    eye_decision_init(&d, &small, 0);
    (void)eyes(&d, 0.10f, 1000);
    t = 1000U + STEP;
    CHECK(hold(&d, 0.85f, 350, &t, &w, false) == EYE_OUT_CLOSED, "closed");
    CHECK(eyes(&d, 0.10f, t) == EYE_OUT_NONE && d.looks_mean > 0.80f, "one open picture: still sure");
    CHECK(eyes(&d, 0.10f, t + STEP) == EYE_OUT_OPEN && !d.looks_closed && d.cancels == 0U, "two: open");
    t0 = t += 2U * STEP;
    (void)hold(&d, 0.70f, 1400, &t, &w, false);
    (void)eyes(&d, 0.10f, t);
    t += STEP;
    CHECK(hold(&d, 0.70f, 1400, &t, &w, false) == EYE_OUT_CLOSED && w - t0 < 2500U + STEP, "in doubt, one open picture: it goes on");

    /* the camera was garbled in between */
    t = awake(&d);
    (void)hold(&d, 0.72f, 700, &t, &w, false);
    for (int i = 0; i < 5; i++, t += STEP) (void)broken(&d, t);
    for (const uint64_t end = t + 1300U; t < end; t += STEP) (void)eyes(&d, 0.72f, t);
    CHECK(!d.garbled_fault && d.looks_since_ms > 2700U, "after a camera fault the doubt starts afresh");

    /* without doubts everything as before: 0.80 counts at once, a reading in the band after a hold does not */
    eye_decision_init(&d, &CFG, 0);
    (void)eyes(&d, 0.10f, 1000);
    (void)away(&d, 0.85f, 1070);
    CHECK(eyes(&d, 0.75f, 1140) == EYE_OUT_NONE && d.eye == EYE_STATE_OPEN, "in the band: wait");
    CHECK(eyes(&d, 0.81f, 1210) == EYE_OUT_CLOSED, "closed");
    for (t = 1280U; t < 3500U; t += STEP) (void)noface(&d, t);
    CHECK(d.no_face_sent && eyes(&d, 0.75f, t) == EYE_OUT_NONE && d.eye == EYE_STATE_UNKNOWN, "a new face in the band: wait");
    eye_decision_config_t none = DOUBT;
    none.doubt_hold_ms = 0U;
    none.sure_thr = 0.90f;
    eye_decision_init(&d, &none, 0);
    CHECK(eyes(&d, 0.65f, 1000) == EYE_OUT_CLOSED && eyes(&d, 0.65f, 1070) == EYE_OUT_NONE, "without doubts the sure level does not matter");
}

/* D-020 and D-035 may delay an alarm, never suppress it: eyes that look closed all the time, whatever the posture does and
 * however sure the readings are, sound within the longest hold and the alarm time */
static uint32_t asleep_ms(bool gaps)
{
    eye_decision_t d;
    uint64_t t = awake(&d), closed_at = 0U;
    const uint64_t t0 = t, step = 50U + (uint64_t)(rand() % 150);
    bool is_away = false, closed = false;
    int sure = rand() % 3; /* readings near the top, in doubt, or both */
    uint64_t gap_end = 0U;
    for (; t < t0 + 30000U; t += step) {
        if (rand() % 8 == 0) is_away = !is_away;
        if (rand() % 20 == 0) sure = rand() % 3;
        if (gaps && t > t0 && gap_end + step <= t && rand() % 40 == 0) gap_end = t + (uint64_t)(rand() % 1400); /* never NO_FACE */
        const float r = (float)(rand() % 1000) / 1000.0f;
        const float p = t == t0 ? 0.70f : (sure == 0 ? 0.80f + 0.2f * r : (sure == 1 ? 0.51f + 0.28f * r : 0.51f + 0.49f * r));
        const eye_out_t out = t < gap_end ? noface(&d, t) : (is_away ? away(&d, p, t) : eyes(&d, p, t));
        if (out == EYE_OUT_CLOSED) {
            closed = true;
            closed_at = t;
        } else if (out != EYE_OUT_NONE) {
            closed = false;
        }
        if (closed && t - closed_at >= DOUBT.doubt_until_ms) return (uint32_t)(t - t0);
    }
    return UINT32_MAX;
}

static void test_never_suppressed(void)
{
    uint32_t worst = 0U, worst_gaps = 0U;
    srand(35);
    for (int i = 0; i < 20000; i++) {
        const uint32_t a = asleep_ms(false), b = asleep_ms(true);
        worst = a > worst ? a : worst;
        worst_gaps = b > worst_gaps ? b : worst_gaps;
    }
    CHECK(worst <= 6500U + 2U * 200U, "never open: an alarm within 6.5 s, on the next picture");
    CHECK(worst > 6000U, "and the longest hold is really used");
    CHECK(worst_gaps <= 6500U + 2U * 200U, "short gaps without a face do not stretch it");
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
    test_doubt();
    test_never_suppressed();
    printf("EYE_DECISION_TESTS %s failures=%d\n", s_fail ? "FAIL" : "PASS", s_fail);
    return s_fail ? 1 : 0;
}
