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

static const yawn_config_t CFG = {0.6f, 0.4f, 1500U, 8000U, 400U}; /* bringup_config.h */

/* p for [t0, t1) at 15 fps; returns the number of yawns reported and the last duration */
static int run(yawn_detect_t *y, uint64_t t0, uint64_t t1, float p, uint32_t *dur)
{
    int n = 0;
    for (uint64_t t = t0; t < t1; t += 66) n += yawn_frame(y, p, t, dur) ? 1 : 0;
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
    run(&y, 1600, 3000, 0.5f, &dur);  /* between off and on: still open */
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
    yawn_frame(&y, 0.6f, 2500, &dur);
    CHECK(!yawn_frame(&y, 0.1f, 2899, &dur) && yawn_frame(&y, 0.1f, 2900, &dur) && dur == 1500U,
          "1500 ms yawn ends 400 ms after the last open frame");
    CHECK(!yawn_frame(&y, 0.59f, 3000, &dur) && !y.open, "below on_thr does not open");
    printf("YAWN_DETECT_TESTS %s failures=%d\n", s_fail ? "FAIL" : "PASS", s_fail);
    return s_fail ? 1 : 0;
}
