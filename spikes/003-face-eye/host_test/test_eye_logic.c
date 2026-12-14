// Host test for eye_logic.c (D-008). Build: gcc -I../firmware/main test_eye_logic.c ../firmware/main/eye_logic.c -lm
#include <stdio.h>
#include <stdlib.h>
#include "eye_logic.h"

static int fails = 0;
#define CHECK(c, msg) do { if (!(c)) { printf("FAIL: %s (line %d)\n", msg, __LINE__); fails++; } } while (0)

static const drowsy_params_t P = {500, 1500, 300, 500, 2000, 0.0f, 0};

static eye_model_t model(void)
{
    eye_model_t m = {1, EYE_FEAT_VGRAD, 0.5f, 0.05f, 1, 3.0f, 0.8f, 0.2f};
    return m;
}

// feeds frames at 40 ms from t to t+dur with value v; returns state after last frame
static drowsy_state_t feed(drowsy_t *d, uint32_t *t, uint32_t dur, int face, float v)
{
    drowsy_state_t s = d->state;
    for (uint32_t e = *t + dur; *t < e; *t += 40) s = drowsy_update(d, *t, face, v);
    return s;
}

static void test_calib(void)
{
    eye_calib_t c;
    eye_calib_reset(&c);
    srand(1);
    for (int i = 0; i < 100; i++) {
        float n = (float)(rand() % 100) / 1000.0f;
        float open[EYE_FEAT_COUNT] = {0.30f + n, 0.80f + n, 0.20f + 3 * n, 0.30f + n, 0.50f + n, 0.20f + 3 * n, 0.50f};
        float closed[EYE_FEAT_COUNT] = {0.28f + n, 0.20f + n, 0.18f + 3 * n, 0.29f + n, 0.40f + n, 0.19f + 3 * n, 0.50f};
        eye_calib_add(&c, 0, open);
        eye_calib_add(&c, 1, closed);
    }
    eye_model_t m;
    CHECK(eye_calib_pick(&c, 20, 0.15f, &m), "pick ok");
    CHECK(m.feat == EYE_FEAT_VGRAD, "picks the separable feature");
    CHECK(m.closed_below == 1, "closed is below");
    CHECK(m.thr > 0.45f && m.thr < 0.6f, "threshold at midpoint");
    eye_calib_t empty;
    eye_calib_reset(&empty);
    CHECK(!eye_calib_pick(&empty, 20, 0.15f, &m), "no samples -> not ok");
}

static void test_states(void)
{
    drowsy_t d;
    eye_model_t m = model();
    drowsy_init(&d, &P, &m);
    uint32_t t = 0;
    CHECK(feed(&d, &t, 2000, 1, 0.8f) == DROWSY_AWAKE, "open -> AWAKE");
    CHECK(feed(&d, &t, 200, 1, 0.2f) == DROWSY_AWAKE, "blink 200 ms stays AWAKE");
    CHECK(feed(&d, &t, 1000, 1, 0.8f) == DROWSY_AWAKE, "open again");
    CHECK(feed(&d, &t, 600, 1, 0.2f) == DROWSY_SUSPECT, "closed 600 ms -> SUSPECT");
    CHECK(feed(&d, &t, 960, 1, 0.2f) == DROWSY_ALARM, "closed 1560 ms -> ALARM");
    CHECK(feed(&d, &t, 200, 1, 0.8f) == DROWSY_ALARM, "open 200 ms keeps ALARM");
    CHECK(feed(&d, &t, 200, 1, 0.8f) == DROWSY_AWAKE, "open 400 ms leaves ALARM");
    // value inside the dead band does not flip the eye state
    CHECK(feed(&d, &t, 2000, 1, 0.47f) == DROWSY_AWAKE, "dead band keeps open");
    // closure with a short face dropout keeps counting
    feed(&d, &t, 800, 1, 0.2f);
    feed(&d, &t, 320, 0, 0.0f);
    CHECK(feed(&d, &t, 480, 1, 0.2f) == DROWSY_ALARM, "short face loss keeps timer -> ALARM");
    feed(&d, &t, 1000, 1, 0.8f);
    CHECK(feed(&d, &t, 2500, 0, 0.0f) == DROWSY_NO_FACE, "face lost 2.5 s -> NO_FACE");
    CHECK(feed(&d, &t, 400, 1, 0.8f) == DROWSY_AWAKE, "face back -> AWAKE");
    float pc = drowsy_perclos(&d);
    CHECK(pc > 0.05f && pc < 0.6f, "perclos in range");
}

static void test_perclos_warn(void)
{
    const drowsy_params_t pw = {500, 1500, 300, 500, 2000, 0.25f, 30000};
    drowsy_t d;
    eye_model_t m = model();
    drowsy_init(&d, &pw, &m);
    uint32_t t = 0;
    // alert: 300 ms blink every 4 s (PERCLOS about 0.07) for 60 s -> never WARN
    int warned = 0;
    for (int i = 0; i < 15; i++) {
        warned |= feed(&d, &t, 3700, 1, 0.8f) == DROWSY_WARN;
        warned |= feed(&d, &t, 300, 1, 0.2f) == DROWSY_WARN;
    }
    CHECK(!warned, "normal blinking never WARN");
    CHECK(drowsy_perclos(&d) > 0.04f && drowsy_perclos(&d) < 0.12f, "blink perclos about 0.07");
    // drowsy: 1.2 s closures every 3 s (no single one reaches ALARM) -> WARN, eyes open at the moment
    drowsy_state_t s = DROWSY_AWAKE;
    for (int i = 0; i < 20; i++) {
        feed(&d, &t, 1800, 1, 0.8f);
        feed(&d, &t, 1200, 1, 0.2f);
        s = feed(&d, &t, 400, 1, 0.8f);
    }
    CHECK(drowsy_perclos(&d) > 0.25f, "slow blinks push perclos up");
    CHECK(s == DROWSY_WARN, "high perclos -> WARN while eyes open");
    // long closure still wins over WARN
    CHECK(feed(&d, &t, 1600, 1, 0.2f) == DROWSY_ALARM, "ALARM beats WARN");
    // alert again for a minute -> back to AWAKE
    feed(&d, &t, 400, 1, 0.8f);
    CHECK(feed(&d, &t, 61000, 1, 0.8f) == DROWSY_AWAKE, "a minute of open eyes clears WARN");
    // not enough face time yet -> no WARN even with closed-heavy start
    drowsy_init(&d, &pw, &m);
    t = 0;
    for (int i = 0; i < 5; i++) {
        feed(&d, &t, 1000, 1, 0.8f);
        s = feed(&d, &t, 1200, 1, 0.2f);
    }
    s = feed(&d, &t, 400, 1, 0.8f);
    CHECK(s == DROWSY_AWAKE, "under perclos_min_ms of data -> no WARN");
}

int main(void)
{
    test_calib();
    test_states();
    test_perclos_warn();
    printf(fails ? "FAILED %d\n" : "ALL PASS\n", fails);
    return fails ? 1 : 0;
}
