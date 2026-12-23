/* Feature 004 T014 (D-019): host tests for components/eye_calib, the guided calibration. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "eye_calib.h"

static int s_fail = 0;
#define CHECK(cond, msg)                                                   \
    do {                                                                   \
        if (!(cond)) {                                                     \
            printf("FAIL %s (line %d)\n", msg, __LINE__);                  \
            s_fail++;                                                      \
        }                                                                  \
    } while (0)

static const eye_calib_config_t CFG = {
    1000U, 5000U, 1000U, 2500U, 900U, 20U, 8U, 0.15f, 0.20f, 0.80f, 0.50f, 3U, 2000U, 1000U,
    0.35f, 0.15f, 0.25f, 400U, 20000U, 0.10f, 0.60f,
};

#define FRAME_MS 60U /* about 17 fps */

/* feeds frames from t0 (inclusive) to t1 (exclusive); returns the first event seen and its time */
static eye_calib_event_t feed(eye_calib_t *c, uint64_t t0, uint64_t t1, bool eye_ok, float p, uint64_t *ev_ms)
{
    for (uint64_t t = t0; t < t1; t += FRAME_MS) {
        const eye_calib_event_t ev = eye_calib_frame(c, eye_ok, p, t);
        if (ev != CALIB_EV_NONE) {
            if (ev_ms) *ev_ms = t;
            return ev;
        }
    }
    return CALIB_EV_NONE;
}

/* runs one attempt from a steady face; open frames p_open, closed frames p_closed (eye_ok_closed) */
static eye_calib_event_t attempt(eye_calib_t *c, uint64_t *t, float p_open, float p_closed, bool closed_ok)
{
    uint64_t at = 0;
    eye_calib_event_t ev = feed(c, *t, *t + 3000U, true, p_open, &at);
    if (ev != CALIB_EV_CUE_OPEN) return ev;
    ev = feed(c, at + FRAME_MS, at + 7000U, true, p_open, &at);
    if (ev != CALIB_EV_CUE_CLOSE) return ev;
    ev = feed(c, at + FRAME_MS, at + 4000U, closed_ok, p_closed, &at);
    *t = at + FRAME_MS;
    return ev;
}

static void test_config(void)
{
    eye_calib_t c;
    CHECK(eye_calib_config_valid(&CFG), "default config valid");
    eye_calib_config_t bad = CFG;
    bad.thr_min = 0.9f;
    CHECK(!eye_calib_config_valid(&bad), "thr_min above thr_max");
    bad = CFG;
    bad.open_settle_ms = 6000U;
    CHECK(!eye_calib_config_valid(&bad), "settle longer than the phase");
    bad = CFG;
    bad.max_attempts = 0U;
    CHECK(!eye_calib_config_valid(&bad), "no attempts");
    bad = CFG;
    bad.fallback_min = 0.9f;
    CHECK(!eye_calib_config_valid(&bad), "fallback above the largest threshold");
    bad = CFG;
    bad.max_open = 0.0f;
    CHECK(!eye_calib_config_valid(&bad), "max_open 0");
    eye_calib_init(&c, &CFG, 0);
    CHECK(c.phase == CALIB_WAIT_FACE && !eye_calib_done(&c), "starts waiting for a face");
}

static void test_happy_path(void)
{
    eye_calib_t c;
    eye_calib_init(&c, &CFG, 0);
    uint64_t at = 0;
    CHECK(feed(&c, 0, 960, true, 0.02f, &at) == CALIB_EV_NONE, "face steady for under 1 s: no cue");
    CHECK(eye_calib_frame(&c, true, 0.02f, 1000) == CALIB_EV_CUE_OPEN, "face steady 1 s: OPEN cue");
    CHECK(c.phase == CALIB_OPEN && c.phase_ms == 1000, "OPEN phase from the cue");
    /* the first second after the cue is ignored: a high p there must not count */
    feed(&c, 1060, 2000, true, 0.95f, NULL);
    CHECK(c.n_open == 0U, "frames inside the open settle time are ignored");
    CHECK(feed(&c, 2000, 6000, true, 0.02f, &at) == CALIB_EV_NONE, "open phase runs 5 s");
    CHECK(eye_calib_frame(&c, true, 0.02f, 6000) == CALIB_EV_CUE_CLOSE, "5 s after the OPEN cue: CLOSE cue");
    CHECK(c.n_open >= 60U, "about 4 s of open frames collected");
    feed(&c, 6060, 6900, true, 0.01f, NULL); /* reaction time, still open: ignored */
    CHECK(c.n_closed == 0U, "frames inside the closed settle time are ignored");
    CHECK(feed(&c, 6900, 8500, true, 0.42f, &at) == CALIB_EV_NONE, "closed phase runs 2.5 s");
    CHECK(eye_calib_frame(&c, true, 0.42f, 8500) == CALIB_EV_CUE_DONE, "2.5 s after the CLOSE cue: DONE cue");
    CHECK(fabsf(c.median_open - 0.02f) < 1e-6f && fabsf(c.median_closed - 0.42f) < 1e-6f, "medians");
    CHECK(fabsf(c.threshold - 0.26f) < 1e-6f && !c.used_default, "threshold = 0.02 + 0.60 x 0.40");
    CHECK(c.phase == CALIB_GRACE && !eye_calib_done(&c), "grace before monitoring");
    CHECK(feed(&c, 8560, 9500, false, 0.9f, NULL) == CALIB_EV_NONE, "no monitoring during the grace");
    CHECK(eye_calib_frame(&c, true, 0.0f, 9500) == CALIB_EV_MONITOR, "1 s after DONE: MONITOR");
    CHECK(eye_calib_done(&c) && eye_calib_frame(&c, true, 0.9f, 9600) == CALIB_EV_NONE, "done: no more events");
}

static void test_medians_and_clamp(void)
{
    eye_calib_t c;
    uint64_t t = 0;
    eye_calib_init(&c, &CFG, 0);
    CHECK(attempt(&c, &t, 0.0f, 1.0f, true) == CALIB_EV_CUE_DONE && fabsf(c.threshold - 0.60f) < 1e-6f,
          "far apart: 0.60 of the way (D-034)");
    eye_calib_init(&c, &CFG, 0);
    t = 0;
    CHECK(attempt(&c, &t, 0.20f, 0.70f, true) == CALIB_EV_CUE_DONE && fabsf(c.threshold - 0.50f) < 1e-6f,
          "closer: the same share");
    eye_calib_init(&c, &CFG, 0);
    t = 0;
    CHECK(attempt(&c, &t, 0.10f, 0.90f, true) == CALIB_EV_CUE_DONE && fabsf(c.threshold - 0.58f) < 1e-6f,
          "open 0.10: 0.58");
    eye_calib_init(&c, &CFG, 0);
    t = 0;
    CHECK(attempt(&c, &t, 0.0f, 0.30f, true) == CALIB_EV_CUE_DONE && fabsf(c.threshold - 0.20f) < 1e-6f,
          "low closed level: clamped up to 0.20");
    eye_calib_config_t loose = CFG;
    loose.max_open = 1.0f;
    eye_calib_init(&c, &loose, 0);
    t = 0;
    CHECK(attempt(&c, &t, 0.70f, 1.0f, true) == CALIB_EV_CUE_DONE && fabsf(c.threshold - 0.80f) < 1e-6f,
          "high open level: clamped down to 0.80");
    /* median, not mean: a few blinks in the open phase do not move it */
    eye_calib_init(&c, &CFG, 0);
    uint64_t at = 0;
    feed(&c, 0, 3000, true, 0.05f, &at); /* OPEN cue at 1000 */
    for (uint64_t ts = at + 1000U; ts < at + 5000U; ts += FRAME_MS) {
        eye_calib_frame(&c, true, ((ts / FRAME_MS) % 10U) == 0U ? 1.0f : 0.05f, ts);
    }
    CHECK(eye_calib_frame(&c, true, 0.05f, at + 5000U) == CALIB_EV_CUE_CLOSE, "CLOSE cue after the blinks");
    CHECK(feed(&c, at + 5000U + FRAME_MS, at + 9000U, true, 0.95f, NULL) == CALIB_EV_CUE_DONE, "DONE");
    CHECK(fabsf(c.median_open - 0.05f) < 1e-6f, "blinks do not move the open median");
}

static void test_failures(void)
{
    eye_calib_t c;
    uint64_t t = 0;
    eye_calib_init(&c, &CFG, 0);
    /* eyes not closed: separation too small */
    CHECK(attempt(&c, &t, 0.05f, 0.10f, true) == CALIB_EV_CUE_FAIL, "closed not distinct: FAIL cue");
    CHECK(strcmp(c.fail_reason, "separation") == 0 && c.attempt == 1U, "reason separation, attempt 1");
    CHECK(c.phase == CALIB_PAUSE, "pause after a failure");
    uint64_t at = 0;
    CHECK(feed(&c, t, t + 1900U, true, 0.05f, &at) == CALIB_EV_NONE, "no cue during the pause");
    /* after the pause a steady face is needed again (1 s), then OPEN */
    CHECK(feed(&c, t + 1900U, t + 6000U, true, 0.05f, &at) == CALIB_EV_CUE_OPEN, "next attempt starts");
    CHECK(at >= t + 2000U + 1000U - FRAME_MS, "after pause + steady face");
    /* closed eyes unreadable (face turned away): too few closed frames */
    eye_calib_init(&c, &CFG, 0);
    t = 0;
    CHECK(attempt(&c, &t, 0.05f, 0.95f, false) == CALIB_EV_CUE_FAIL && strcmp(c.fail_reason, "closed_frames") == 0,
          "no readable closed frames: FAIL closed_frames");
    /* open eyes unreadable */
    eye_calib_init(&c, &CFG, 0);
    feed(&c, 0, 3000, true, 0.05f, &at); /* OPEN cue */
    feed(&c, at + FRAME_MS, at + 5000U, false, 0.05f, NULL);
    CHECK(eye_calib_frame(&c, false, 0.05f, at + 5000U) == CALIB_EV_CUE_CLOSE, "CLOSE cue comes on time anyway");
    feed(&c, at + 5000U + FRAME_MS, at + 7500U, true, 0.95f, NULL);
    CHECK(eye_calib_frame(&c, true, 0.95f, at + 7500U) == CALIB_EV_CUE_FAIL && strcmp(c.fail_reason, "open_frames") == 0,
          "no readable open frames: FAIL open_frames");
}

static void test_give_up(void)
{
    eye_calib_t c;
    uint64_t t = 0;
    eye_calib_init(&c, &CFG, 0);
    CHECK(attempt(&c, &t, 0.05f, 0.08f, true) == CALIB_EV_CUE_FAIL, "attempt 1 fails");
    t += 2100U;
    CHECK(attempt(&c, &t, 0.05f, 0.08f, true) == CALIB_EV_CUE_FAIL, "attempt 2 fails");
    t += 2100U;
    CHECK(attempt(&c, &t, 0.05f, 0.08f, true) == CALIB_EV_DEFAULT, "attempt 3 fails: DEFAULT");
    CHECK(c.used_default && c.used_fallback && c.attempt == 3U, "gave up: threshold from the open eyes");
    CHECK(fabsf(c.threshold - 0.25f) < 1e-6f, "open 0.05 + 0.15 is below the fallback minimum: 0.25");
    uint64_t at = 0;
    CHECK(feed(&c, t, t + 1500U, true, 0.05f, &at) == CALIB_EV_MONITOR, "monitoring after the grace");
    CHECK(eye_calib_done(&c), "done with the default");
    /* restart gives a fresh budget */
    eye_calib_restart(&c, false, at + 100U);
    CHECK(c.phase == CALIB_WAIT_FACE && c.attempt == 0U && !c.used_default && !eye_calib_done(&c), "restart");
    t = at + 200U;
    CHECK(attempt(&c, &t, 0.0f, 1.0f, true) == CALIB_EV_CUE_DONE && fabsf(c.threshold - 0.60f) < 1e-6f,
          "restart calibrates again");
}

/* an open phase with a share of high frames (noise, blinks), then eyes that stay open: attempt fails */
static eye_calib_event_t noisy_open(eye_calib_t *c, uint64_t *t, float low, float high, unsigned high_of_10)
{
    uint64_t at = 0;
    eye_calib_event_t ev = feed(c, *t, *t + 6000U, true, low, &at);
    if (ev != CALIB_EV_CUE_OPEN) return ev;
    unsigned n = 0;
    for (uint64_t ts = at + FRAME_MS; ts < at + 5000U; ts += FRAME_MS, n++) {
        eye_calib_frame(c, true, n % 10U < high_of_10 ? high : low, ts);
    }
    ev = eye_calib_frame(c, true, low, at + 5000U);
    if (ev != CALIB_EV_CUE_CLOSE) return ev;
    ev = feed(c, at + 5000U + FRAME_MS, at + 9000U, true, low, &at);
    *t = at + FRAME_MS;
    return ev;
}

static void test_fallback(void)
{
    eye_calib_t c;
    uint64_t t = 0;
    /* D-025: noisy open eyes (glasses, talking): the 90 % point counts, not the median */
    eye_calib_init(&c, &CFG, 0);
    for (int i = 0; i < 2; i++) CHECK(noisy_open(&c, &t, 0.10f, 0.40f, 3U) == CALIB_EV_CUE_FAIL, "noisy attempt fails");
    CHECK(noisy_open(&c, &t, 0.10f, 0.40f, 3U) == CALIB_EV_DEFAULT, "third noisy attempt: give up");
    CHECK(c.used_default && c.used_fallback && fabsf(c.threshold - 0.55f) < 1e-6f, "threshold 0.40 + 0.15");
    /* few blinks (under 10 %) do not raise it */
    eye_calib_init(&c, &CFG, 0);
    t = 0;
    for (int i = 0; i < 3; i++) (void)noisy_open(&c, &t, 0.15f, 1.0f, 0U);
    CHECK(fabsf(c.threshold - 0.30f) < 1e-6f, "quiet open eyes 0.15: 0.30");
    /* the attempt with the calmest open eyes is used, whichever it was */
    eye_calib_init(&c, &CFG, 0);
    t = 0;
    (void)noisy_open(&c, &t, 0.02f, 0.30f, 2U);
    (void)noisy_open(&c, &t, 0.20f, 0.60f, 4U);
    (void)noisy_open(&c, &t, 0.25f, 0.70f, 4U);
    CHECK(c.used_fallback && fabsf(c.threshold - 0.45f) < 1e-6f, "from attempt 1: 0.30 + 0.15");
    /* never above the largest threshold */
    eye_calib_init(&c, &CFG, 0);
    t = 0;
    for (int i = 0; i < 3; i++) (void)noisy_open(&c, &t, 0.30f, 0.95f, 3U);
    CHECK(c.used_fallback && fabsf(c.threshold - 0.80f) < 1e-6f, "very noisy open eyes: capped at 0.80");
    /* no readable open phase at all, or the fallback switched off: the default */
    eye_calib_init(&c, &CFG, 0);
    t = 0;
    for (int i = 0; i < 3; i++) {
        uint64_t at = 0;
        CHECK(feed(&c, t, t + 6000U, true, 0.05f, &at) == CALIB_EV_CUE_OPEN, "OPEN cue");
        const eye_calib_event_t ev = feed(&c, at + FRAME_MS, at + 5100U, false, 0.0f, &at);
        CHECK(ev == CALIB_EV_CUE_CLOSE, "CLOSE cue");
        (void)feed(&c, at + FRAME_MS, at + 4000U, true, 0.9f, &at);
        t = at + FRAME_MS;
    }
    CHECK(c.used_default && !c.used_fallback && fabsf(c.threshold - 0.50f) < 1e-6f, "no open frames: 0.50");
    eye_calib_config_t off = CFG;
    off.fallback_margin = 0.0f;
    eye_calib_init(&c, &off, 0);
    t = 0;
    for (int i = 0; i < 3; i++) (void)noisy_open(&c, &t, 0.05f, 0.05f, 0U);
    CHECK(c.used_default && !c.used_fallback && fabsf(c.threshold - 0.50f) < 1e-6f, "margin 0: 0.50");
    /* a restart forgets the open eyes of the driver before */
    eye_calib_restart(&c, false, t);
    CHECK(!c.have_open && !c.used_fallback, "restart clears the fallback");
}

/* D-025: the board accepted open 0.385 / closed 0.618 (threshold 0.50) from a person not following the cues */
static void test_open_high(void)
{
    eye_calib_t c;
    uint64_t t = 0;
    eye_calib_init(&c, &CFG, 0);
    CHECK(attempt(&c, &t, 0.385f, 0.618f, true) == CALIB_EV_CUE_FAIL && strcmp(c.fail_reason, "open_high") == 0,
          "open eyes read as half closed: refused");
    t += 2100U;
    CHECK(attempt(&c, &t, 0.02f, 0.60f, true) == CALIB_EV_CUE_DONE && fabsf(c.threshold - 0.368f) < 1e-6f &&
              !c.used_default && !c.used_fallback, "the next good attempt counts as usual");
}

static void test_posture_baseline(void)
{
    eye_calib_t c;
    eye_calib_init(&c, &CFG, 0);
    const posture_t far_away = {60.0f, 10.0f, 10.0f, 2.0f, 45.0f, 0.5f};
    const posture_t sit = {27.0f, 177.0f, 67.0f, 0.46f, 1.0f, 0.1f};
    eye_calib_posture(&c, &sit, 500);
    CHECK(c.n_pose == 0U, "no posture samples while waiting for a face");
    uint64_t at = 0;
    feed(&c, 0, 3000, true, 0.02f, &at); /* OPEN cue at 1000 */
    for (uint64_t t = at + FRAME_MS; t < at + 1000U; t += FRAME_MS) {
        eye_calib_posture(&c, &far_away, t); /* reaction time: ignored */
        eye_calib_frame(&c, true, 0.02f, t);
    }
    CHECK(c.n_pose == 0U, "posture samples in the settle time are ignored");
    for (uint64_t t = at + 1000U; t < at + 5000U; t += FRAME_MS) {
        posture_t p = sit;
        p.cy += (float)((t / FRAME_MS) % 3U); /* small jitter */
        eye_calib_posture(&c, &p, t);
        eye_calib_frame(&c, true, 0.02f, t);
    }
    CHECK(c.n_pose >= 60U, "open-phase posture samples kept");
    CHECK(eye_calib_frame(&c, true, 0.02f, at + 5000U) == CALIB_EV_CUE_CLOSE, "CLOSE cue");
    const uint32_t kept = c.n_pose;
    eye_calib_posture(&c, &far_away, at + 5100U);
    CHECK(c.n_pose == kept, "no posture samples in the closed phase");
    CHECK(!c.posture.valid, "no baseline before the attempt finishes");
    CHECK(feed(&c, at + 5000U + FRAME_MS, at + 9000U, true, 0.95f, NULL) == CALIB_EV_CUE_DONE, "DONE");
    CHECK(c.posture.valid && c.posture.base.d == 27.0f && c.posture.base.cx == 177.0f && c.posture.base.yaw == 0.1f,
          "baseline medians d, cx, yaw");
    CHECK(c.posture.base.cy >= 67.0f && c.posture.base.cy <= 69.0f && fabsf(c.posture.base.pitch - 0.46f) < 1e-6f,
          "baseline medians cy, pitch");
    /* the closed phase can fail and the open-phase posture still makes a baseline */
    eye_calib_init(&c, &CFG, 0);
    feed(&c, 0, 3000, true, 0.02f, &at);
    for (uint64_t t = at + 1000U; t < at + 5000U; t += FRAME_MS) {
        eye_calib_posture(&c, &sit, t);
        eye_calib_frame(&c, true, 0.02f, t);
    }
    eye_calib_frame(&c, true, 0.02f, at + 5000U);
    CHECK(feed(&c, at + 5000U + FRAME_MS, at + 9000U, true, 0.05f, NULL) == CALIB_EV_CUE_FAIL, "attempt fails");
    CHECK(c.posture.valid && c.posture.base.d == 27.0f, "baseline from the open phase of a failed attempt");
    /* too few posture samples: no baseline */
    eye_calib_init(&c, &CFG, 0);
    feed(&c, 0, 3000, true, 0.02f, &at);
    for (uint64_t t = at + 1000U; t < at + 5000U; t += FRAME_MS) {
        if (t < at + 1500U) eye_calib_posture(&c, &sit, t); /* about 9 samples */
        eye_calib_frame(&c, true, 0.02f, t);
    }
    eye_calib_frame(&c, true, 0.02f, at + 5000U);
    feed(&c, at + 5000U + FRAME_MS, at + 9000U, true, 0.95f, NULL);
    CHECK(eye_calib_done(&c) || c.phase == CALIB_GRACE, "calibrated");
    CHECK(!c.posture.valid, "under min_open_frames posture samples: no baseline");
    eye_calib_restart(&c, false, at + 9500U);
    CHECK(!c.posture.valid && c.n_pose == 0U, "restart clears the baseline");
}

static void test_face_and_time(void)
{
    eye_calib_t c;
    eye_calib_init(&c, &CFG, 0);
    feed(&c, 0, 900, true, 0.05f, NULL);
    CHECK(feed(&c, 900, 1300, false, 0.0f, NULL) == CALIB_EV_NONE, "face lost while waiting");
    CHECK(eye_calib_frame(&c, true, 0.05f, 1300) == CALIB_EV_NONE, "gone for more than 400 ms: steady timer restarted at 1300");
    CHECK(feed(&c, 1360, 2260, true, 0.05f, NULL) == CALIB_EV_NONE, "still under 1 s");
    CHECK(eye_calib_frame(&c, true, 0.05f, 2300) == CALIB_EV_CUE_OPEN, "steady 1 s from 1300: OPEN at 2300");
    CHECK(eye_calib_frame(&c, true, 0.05f, 1500) == CALIB_EV_NONE && c.last_ms == 2300, "frame from the past ignored");
}

/* D-028: a face that is found only now and then */
static eye_calib_event_t flicker(eye_calib_t *c, uint64_t t0, uint64_t len, uint32_t on_ms, uint32_t off_ms, float p,
                                 uint64_t *ev_ms)
{
    for (uint64_t t = t0; t < t0 + len; t += FRAME_MS) {
        const bool ok = (t - t0) % (on_ms + off_ms) < on_ms;
        const eye_calib_event_t ev = eye_calib_frame(c, ok, ok ? p : 0.0f, t);
        if (ev != CALIB_EV_NONE) {
            *ev_ms = t;
            return ev;
        }
    }
    return CALIB_EV_NONE;
}

static void test_waiting_ends(void)
{
    eye_calib_config_t bad = CFG;
    bad.steady_gap_ms = 1000U;
    CHECK(!eye_calib_config_valid(&bad), "gap as long as the steady time");
    bad = CFG;
    bad.max_hyst = 0.2f;
    CHECK(!eye_calib_config_valid(&bad), "hysteresis as large as the lowest threshold");
    bad = CFG;
    bad.at = 0.0f;
    CHECK(!eye_calib_config_valid(&bad), "threshold on the open eyes");
    bad.at = 1.0f;
    CHECK(!eye_calib_config_valid(&bad), "threshold on the closed eyes");

    eye_calib_t c;
    uint64_t at = 0;
    /* every second or third picture has a face: that is steady enough */
    eye_calib_init(&c, &CFG, 0);
    CHECK(flicker(&c, 0, 3000, 60U, 180U, 0.05f, &at) == CALIB_EV_CUE_OPEN && at < 1300U, "single missed pictures: starts");
    /* gaps of 600 ms are not; after 20 s of that the default threshold monitors */
    eye_calib_init(&c, &CFG, 0);
    CHECK(flicker(&c, 0, 19900, 300U, 600U, 0.05f, &at) == CALIB_EV_NONE, "unsteady: waits");
    CHECK(flicker(&c, 19980, 3000, 300U, 600U, 0.05f, &at) == CALIB_EV_DEFAULT && c.used_default && !c.used_fallback &&
              c.threshold == 0.50f && strcmp(c.fail_reason, "unsteady") == 0,
          "but not for ever: default threshold");
    CHECK(feed(&c, at + FRAME_MS, at + 1500U, true, 0.05f, &at) == CALIB_EV_MONITOR && eye_calib_done(&c), "and monitoring starts");
    /* nobody there: no limit; the time starts with the first face */
    eye_calib_init(&c, &CFG, 0);
    CHECK(feed(&c, 0, 600000, false, 0.0f, NULL) == CALIB_EV_NONE && c.phase == CALIB_WAIT_FACE, "empty seat: waits 10 min");
    CHECK(flicker(&c, 600000, 15000, 300U, 600U, 0.05f, &at) == CALIB_EV_NONE, "somebody comes: own 20 s");
    CHECK(feed(&c, 615000, 625000, false, 0.0f, NULL) == CALIB_EV_NONE, "leaves again");
    CHECK(flicker(&c, 625000, 15000, 300U, 600U, 0.05f, &at) == CALIB_EV_NONE, "the next one starts at zero");

    /* asked for later: whatever the reason, it ends after 20 s and the caller keeps its threshold */
    uint64_t t = 0;
    eye_calib_init(&c, &CFG, 0);
    CHECK(attempt(&c, &t, 0.05f, 0.85f, true) == CALIB_EV_CUE_DONE, "calibrated");
    CHECK(feed(&c, t, t + 2000U, true, 0.05f, &at) == CALIB_EV_MONITOR, "monitoring");
    eye_calib_restart(&c, true, 100000);
    CHECK(feed(&c, 100000, 119900, false, 0.0f, NULL) == CALIB_EV_NONE, "asked for with nobody in view");
    CHECK(feed(&c, 119940, 121000, false, 0.0f, &at) == CALIB_EV_KEEP && eye_calib_done(&c), "given up after 20 s");
    CHECK(feed(&c, 121020, 140000, true, 0.05f, NULL) == CALIB_EV_NONE, "and stays over");
    eye_calib_restart(&c, true, 200000);
    CHECK(flicker(&c, 200000, 30000, 300U, 600U, 0.05f, &at) == CALIB_EV_KEEP, "unsteady: keep as well");
    /* a failed attempt first: the wait of the next one is counted from its own start */
    eye_calib_restart(&c, true, 300000);
    t = 300000;
    CHECK(attempt(&c, &t, 0.05f, 0.05f, true) == CALIB_EV_CUE_FAIL, "eyes not closed: fails");
    CHECK(feed(&c, t, t + 21000U, false, 0.0f, NULL) == CALIB_EV_NONE, "pause 2 s, then 20 s");
    CHECK(feed(&c, t + 21000U, t + 23000U, false, 0.0f, &at) == CALIB_EV_KEEP, "then given up");
    /* D-034: three failed attempts change nothing either: the caller goes on with the levels in use */
    eye_calib_restart(&c, true, 350000);
    t = 350000;
    CHECK(attempt(&c, &t, 0.05f, 0.05f, true) == CALIB_EV_CUE_FAIL, "attempt 1 of a driver who does not follow the beeps");
    t += 2100U;
    CHECK(attempt(&c, &t, 0.05f, 0.05f, true) == CALIB_EV_CUE_FAIL, "attempt 2");
    t += 2100U;
    CHECK(attempt(&c, &t, 0.05f, 0.05f, true) == CALIB_EV_KEEP && eye_calib_done(&c) && !c.used_default, "attempt 3: over, nothing changed");
    CHECK(feed(&c, t, t + 20000U, true, 0.05f, NULL) == CALIB_EV_NONE, "no MONITOR with other levels after it");
    /* without a threshold to keep (first calibration still running) the button starts it again in full */
    eye_calib_restart(&c, false, 400000);
    CHECK(feed(&c, 400000, 460000, false, 0.0f, NULL) == CALIB_EV_NONE, "no KEEP without something to keep");
}

static void test_hysteresis(void)
{
    eye_calib_t c;
    uint64_t t = 0;
    eye_calib_init(&c, &CFG, 0);
    CHECK(c.hyst == 0.10f, "default hysteresis");
    CHECK(attempt(&c, &t, 0.05f, 0.85f, true) == CALIB_EV_CUE_DONE && fabsf(c.hyst - 0.10f) < 1e-6f, "far apart: the usual one");
    t = 0;
    eye_calib_init(&c, &CFG, 0);
    CHECK(attempt(&c, &t, 0.30f, 0.46f, true) == CALIB_EV_CUE_DONE, "just far enough apart");
    CHECK(c.threshold - c.hyst > 0.30f + 0.03f && fabsf(c.hyst - 0.048f) < 1e-5f, "back to OPEN above the open eyes");
    /* the D-025 fallback measures from the 90 % point */
    t = 0;
    eye_calib_init(&c, &CFG, 0);
    for (int i = 0; i < 3; i++) {
        (void)attempt(&c, &t, 0.40f, 0.42f, true);
        t += 1500U;
    }
    CHECK(c.used_fallback && fabsf(c.threshold - 0.55f) < 1e-5f && fabsf(c.hyst - 0.075f) < 1e-5f, "fallback: half the margin");
}

int main(void)
{
    test_waiting_ends();
    test_hysteresis();
    test_config();
    test_happy_path();
    test_medians_and_clamp();
    test_failures();
    test_give_up();
    test_fallback();
    test_open_high();
    test_face_and_time();
    test_posture_baseline();
    printf("EYE_CALIB_TESTS %s failures=%d\n", s_fail ? "FAIL" : "PASS", s_fail);
    return s_fail ? 1 : 0;
}
