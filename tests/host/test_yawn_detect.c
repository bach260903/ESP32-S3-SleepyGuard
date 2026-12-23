/* Feature 006: yawn episodes. Host test (gcc -std=c11 -Wall -Wextra -Werror). */
#include <stdio.h>
#include <string.h>

#include "yawn_detect.h"

static int s_fail = 0;
#define CHECK(cond, msg)                                                                                         \
    do {                                                                                                         \
        if (!(cond)) {                                                                                           \
            printf("FAIL %s (line %d)\n", msg, __LINE__);                                                        \
            s_fail++;                                                                                            \
        }                                                                                                        \
    } while (0)

static const yawn_config_t CFG = {0.6f, 0.4f, 1500U, 8000U, 400U, 0.80f, 0.25f, 30000U}; /* bringup_config.h */

/* p for [t0, t1) at 15 fps; returns the number of yawns reported and the last duration */
static int run(yawn_detect_t *y, uint64_t t0, uint64_t t1, float p, uint32_t *dur)
{
    int n = 0;
    for (uint64_t t = t0; t < t1; t += 66) n += yawn_frame(y, p, t, dur) ? 1 : 0;
    return n;
}

/* somebody eats or rests a hand on the chin: readings all over the scale, changing every few pictures, open for
 * `share` of the time in stretches of up to 4 s (as on 2026-12-23) */
static unsigned s_rand = 1U;
static float rnd(void)
{
    s_rand = s_rand * 1103515245U + 12345U;
    return (float)((s_rand >> 16) & 0x7fffU) / 32768.0f;
}

static int restless(yawn_detect_t *y, uint64_t t0, uint64_t t1, float share, float lo, float hi)
{
    int n = 0;
    for (uint64_t t = t0; t < t1;) {
        const bool open = rnd() < share;
        const uint64_t len = 300U + (uint64_t)(3700.0f * rnd());
        for (const uint64_t end = t + len; t < end && t < t1; t += 66U) {
            n += yawn_frame(y, open ? lo + (hi - lo) * rnd() : 0.35f * rnd(), t, NULL) ? 1 : 0;
        }
    }
    return n;
}

int main(void)
{
    CHECK(yawn_config_valid(&CFG), "config valid");
    yawn_config_t c = CFG;
    c.off_thr = 0.7f;
    CHECK(!yawn_config_valid(&c), "off above on: invalid");
    c = CFG;
    c.max_ms = 1000U;
    CHECK(!yawn_config_valid(&c), "max below min: invalid");
    c = CFG;
    c.mean_thr = 0.3f;
    CHECK(!yawn_config_valid(&c), "mean below off_thr: invalid");
    c = CFG;
    c.busy_max = 1.0f;
    CHECK(!yawn_config_valid(&c), "busy limit 1: invalid");
    c = CFG;
    c.busy_ms = 5000U;
    CHECK(!yawn_config_valid(&c), "busy time shorter than a yawn: invalid");
    CHECK(!yawn_config_valid(NULL), "NULL invalid");

    yawn_detect_t y;
    memset(&y, 0xA5, sizeof(y));
    yawn_init(&y, &CFG);
    CHECK(!y.open && y.yawns == 0U && y.too_long == 0U, "init clears");
    uint32_t dur = 0;
    CHECK(run(&y, 0, 1000, 0.1f, &dur) == 0, "closed mouth: nothing");
    CHECK(run(&y, 1000, 5000, 0.9f, &dur) == 0, "open 4 s: nothing yet (counted at the end)");
    CHECK(run(&y, 5000, 6000, 0.1f, &dur) == 1 && dur >= 3900U && dur <= 4000U && y.yawns == 1U,
          "mouth closes: one 4 s yawn");
    /* talking: short openings */
    for (uint64_t t = 7000; t < 20000; t += 600) {
        run(&y, t, t + 300, 0.8f, &dur);
        CHECK(run(&y, t + 300, t + 600, 0.1f, &dur) == 0, "talking (0.3 s openings): no yawn");
    }
    /* a dip shorter than the gap and missing frames do not split a yawn */
    yawn_init(&y, &CFG);
    run(&y, 0, 1000, 0.9f, &dur);
    run(&y, 1000, 1150, 0.2f, &dur);  /* dip */
    run(&y, 1150, 1350, -1.0f, &dur); /* no reading: about 360 ms since the last open frame */
    CHECK(y.open, "dip + missing frames under 400 ms: still open");
    run(&y, 1600, 2000, 0.5f, &dur);  /* between off and on: still open */
    run(&y, 2000, 3000, 0.9f, &dur);
    CHECK(run(&y, 3000, 4000, 0.1f, &dur) == 1 && y.yawns == 1U, "one yawn, not two");
    /* too short, too long */
    yawn_init(&y, &CFG);
    run(&y, 0, 1300, 0.9f, &dur);
    CHECK(run(&y, 1300, 2500, 0.1f, &dur) == 0, "1.3 s opening: not a yawn");
    run(&y, 3000, 13000, 0.9f, &dur);
    CHECK(run(&y, 13000, 14000, 0.1f, &dur) == 0 && y.too_long == 1U, "10 s open mouth: not counted");
    /* exactly at the limits */
    yawn_init(&y, &CFG);
    CHECK(!yawn_frame(&y, 0.6f, 1000, &dur) && y.open, "on_thr opens");
    yawn_frame(&y, 1.0f, 2000, &dur);
    yawn_frame(&y, 1.0f, 2500, &dur);
    CHECK(!yawn_frame(&y, 0.1f, 2899, &dur) && yawn_frame(&y, 0.1f, 2900, &dur) && dur == 1500U,
          "1500 ms yawn ends 400 ms after the last open frame");
    CHECK(!yawn_frame(&y, 0.59f, 3000, &dur) && !y.open, "below on_thr does not open");

    /* D-032: a yawn stands out from a closed mouth */
    yawn_init(&y, &CFG);
    run(&y, 0, 60000, 0.05f, &dur);
    run(&y, 60000, 64000, 0.75f, &dur);
    CHECK(run(&y, 64000, 65000, 0.05f, &dur) == 0 && y.refused == 1U, "4 s half open (p 0.75): not a yawn");
    run(&y, 70000, 74000, 0.9f, &dur);
    CHECK(run(&y, 74000, 75000, 0.05f, &dur) == 1, "the next clear one counts");
    /* twenty minutes of a restless mouth, however high the readings go */
    for (int k = 0; k < 8; k++) {
        yawn_init(&y, &CFG);
        run(&y, 0, 60000, 0.03f, &dur);
        /* every second time so high that only the busy rule can tell: it still refuses nine of ten */
        const int n = restless(&y, 60000, 1260000, 0.4f + 0.05f * (float)k, k % 2 ? 0.75f : 0.45f, 1.0f);
        CHECK(k % 2 ? 10U * (unsigned)n < y.refused : n == 0, "restless mouth for 20 min: no yawns");
        CHECK(y.refused >= 25U && !yawn_countable(&y), "the rule before would have counted dozens");
        /* then the mouth stays closed: after a minute a yawn counts again */
        run(&y, 1260000, 1320000, 0.03f, &dur);
        CHECK(yawn_countable(&y), "calm again");
        run(&y, 1320000, 1324000, 0.95f, &dur);
        CHECK(run(&y, 1324000, 1325000, 0.03f, &dur) == 1, "a real yawn after it");
    }
    /* a yawn while the mouth is busy does not count, but it does not keep the mouth busy for ever either */
    yawn_init(&y, &CFG);
    (void)restless(&y, 0, 120000, 0.6f, 0.45f, 0.95f);
    run(&y, 120000, 121000, 0.03f, &dur);
    run(&y, 121000, 125000, 0.97f, &dur);
    CHECK(run(&y, 125000, 126000, 0.03f, &dur) == 0, "busy: not counted");
    /* chatting (open for a sixth of the time in short moments), then a yawn */
    yawn_init(&y, &CFG);
    for (uint64_t t = 0; t < 120000; t += 1500) {
        run(&y, t, t + 260, 0.8f, &dur);
        run(&y, t + 260, t + 1500, 0.05f, &dur);
    }
    CHECK(yawn_countable(&y), "chatting is not busy");
    run(&y, 120000, 124000, 0.95f, &dur);
    CHECK(run(&y, 124000, 125000, 0.05f, &dur) == 1, "a yawn in the middle of a chat");
    /* one yawn after the other, 5 s each with 20 s between them: all count */
    yawn_init(&y, &CFG);
    int many = 0;
    for (uint64_t t = 0; t < 250000; t += 25000) {
        many += run(&y, t, t + 20000, 0.05f, &dur);
        many += run(&y, t + 20000, t + 25000, 0.95f, &dur);
    }
    many += run(&y, 250000, 251000, 0.05f, &dur);
    CHECK(many == 10, "a fit of yawning counts in full");
    /* a hand in front of the mouth for 100 s, then a closed mouth: calm again within a minute */
    yawn_init(&y, &CFG);
    run(&y, 0, 100000, 0.9f, &dur);
    run(&y, 100000, 150000, 0.03f, &dur);
    CHECK(y.too_long == 1U && yawn_countable(&y), "one very long open mouth is forgotten like the others");
    /* nobody there for a while says nothing about the mouth */
    yawn_init(&y, &CFG);
    (void)restless(&y, 0, 120000, 0.6f, 0.45f, 0.95f);
    const float busy = y.busy;
    run(&y, 120000, 300000, -1.0f, &dur);
    run(&y, 300000, 300200, 0.03f, &dur);
    CHECK(!y.open && y.busy > 0.9f * busy, "three minutes without a face do not calm it");
    printf("YAWN_DETECT_TESTS %s failures=%d\n", s_fail ? "FAIL" : "PASS", s_fail);
    return s_fail ? 1 : 0;
}
