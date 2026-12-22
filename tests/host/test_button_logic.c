/* Feature 007 (D-026): host tests for components/button_logic (gcc -std=c11 -Wall -Wextra -Werror). */
#include <stdio.h>
#include <string.h>

#include "button_logic.h"

static int s_fail = 0;
#define CHECK(cond, msg)                                                   \
    do {                                                                   \
        if (!(cond)) {                                                     \
            printf("FAIL %s (line %d)\n", msg, __LINE__);                  \
            s_fail++;                                                      \
        }                                                                  \
    } while (0)

static const button_config_t CFG = {30U, 2000U};

typedef struct {
    int press, hold;
    uint64_t press_ms, hold_ms;
} seen_t;

/* samples every 10 ms from *t for len ms with a constant level */
static void run(button_t *b, uint64_t *t, uint64_t len, bool down, seen_t *s)
{
    for (const uint64_t end = *t + len; *t < end; *t += 10U) {
        const button_event_t ev = button_sample(b, down, *t);
        if (ev == BUTTON_EV_PRESS) {
            s->press++;
            s->press_ms = *t;
        } else if (ev == BUTTON_EV_HOLD) {
            s->hold++;
            s->hold_ms = *t;
        }
    }
}

int main(void)
{
    button_t b;
    seen_t s = {0};
    uint64_t t = 0;
    button_config_t bad = CFG;
    CHECK(button_config_valid(&CFG) && !button_config_valid(NULL), "config valid");
    bad.hold_ms = 30U;
    CHECK(!button_config_valid(&bad), "hold must be longer than the debounce");

    /* short press: one PRESS while still down, no HOLD, nothing on the release */
    button_init(&b, &CFG, 0);
    run(&b, &t, 500, false, &s);
    CHECK(s.press == 0 && s.hold == 0, "released: no event");
    run(&b, &t, 300, true, &s);
    CHECK(s.press == 1 && s.press_ms >= 530U && s.press_ms <= 540U, "PRESS after the debounce, while down");
    run(&b, &t, 500, false, &s);
    CHECK(s.press == 1 && s.hold == 0, "short press: no HOLD, nothing on the release");

    /* long press: PRESS, then HOLD once at 2 s, however long it stays down */
    memset(&s, 0, sizeof s);
    const uint64_t t0 = t;
    run(&b, &t, 6000, true, &s);
    CHECK(s.press == 1 && s.hold == 1, "long press: one PRESS and one HOLD");
    CHECK(s.hold_ms >= t0 + 2000U && s.hold_ms <= t0 + 2010U, "HOLD 2 s after the button went down");
    run(&b, &t, 200, false, &s);
    run(&b, &t, 200, true, &s);
    CHECK(s.press == 2 && s.hold == 1, "the next press counts again");
    run(&b, &t, 200, false, &s);

    /* contact bounce: 10 ms spikes give nothing, a bouncing press gives one PRESS */
    memset(&s, 0, sizeof s);
    for (int i = 0; i < 20; i++) run(&b, &t, 10, i % 2 == 0, &s);
    CHECK(s.press == 0, "spikes shorter than the debounce are ignored");
    run(&b, &t, 300, true, &s);
    for (int i = 0; i < 6; i++) run(&b, &t, 10, i % 2 == 0, &s);
    run(&b, &t, 300, true, &s);
    CHECK(s.press == 1, "bounce during a press: still one PRESS");
    run(&b, &t, 1500, true, &s);
    CHECK(s.hold == 1, "bounce does not restart the hold time");
    run(&b, &t, 200, false, &s);

    /* down at power-up (boot button held, shorted pin): nothing until it was released once */
    memset(&s, 0, sizeof s);
    button_init(&b, &CFG, t);
    run(&b, &t, 10000, true, &s);
    CHECK(s.press == 0 && s.hold == 0, "down since the start: no event at all");
    run(&b, &t, 100, false, &s);
    run(&b, &t, 100, true, &s);
    CHECK(s.press == 1, "works after the first release");

    /* time going backwards is ignored */
    CHECK(button_sample(&b, true, 5) == BUTTON_EV_NONE && b.last_ms > 5U, "a sample from the past is ignored");
    CHECK(strcmp(button_event_name(BUTTON_EV_HOLD), "HOLD") == 0, "names");
    printf("BUTTON_LOGIC_TESTS %s failures=%d\n", s_fail ? "FAIL" : "PASS", s_fail);
    return s_fail ? 1 : 0;
}
