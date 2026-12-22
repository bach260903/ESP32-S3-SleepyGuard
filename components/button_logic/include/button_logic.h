#ifndef BUTTON_LOGIC_H
#define BUTTON_LOGIC_H

/* Feature 007, D-026: one push button -> PRESS (as soon as it is down) and HOLD (kept down). Pure C,
 * monotonic milliseconds from the caller, host tested. A button that is already down at the start (or a
 * shorted pin) gives nothing until it has been seen released once. */

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t debounce_ms; /* the level must stay this long before it counts (30) */
    uint32_t hold_ms;     /* down this long: HOLD, once per press (2000) */
} button_config_t;

typedef enum {
    BUTTON_EV_NONE = 0,
    BUTTON_EV_PRESS, /* debounced press, reported while the button is still down */
    BUTTON_EV_HOLD,  /* still down after hold_ms; the same press has reported PRESS before */
} button_event_t;

typedef struct {
    button_config_t config;
    bool raw;            /* last sampled level (true: down) */
    uint64_t raw_ms;     /* since when */
    bool down;           /* debounced */
    uint64_t down_ms;    /* start of the current press */
    bool armed;          /* seen released since the start */
    bool hold_sent;
    uint64_t last_ms;
} button_t;

bool button_config_valid(const button_config_t *config);
void button_init(button_t *b, const button_config_t *config, uint64_t now_ms);
/* One sample of the pin (down: the button is pushed). Call it every few milliseconds. */
button_event_t button_sample(button_t *b, bool down, uint64_t at_ms);
const char *button_event_name(button_event_t ev);

#ifdef __cplusplus
}
#endif

#endif
