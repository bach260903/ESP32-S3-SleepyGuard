/* Feature 007, D-026: push button events. See include/button_logic.h. */
#include "button_logic.h"

#include <stddef.h>

bool button_config_valid(const button_config_t *config)
{
    return config != NULL && config->debounce_ms > 0U && config->hold_ms > config->debounce_ms;
}

void button_init(button_t *b, const button_config_t *config, uint64_t now_ms)
{
    b->config = *config;
    b->raw = false;
    b->raw_ms = now_ms;
    b->down = false;
    b->down_ms = now_ms;
    b->armed = false;
    b->hold_sent = false;
    b->last_ms = now_ms;
}

button_event_t button_sample(button_t *b, bool down, uint64_t at_ms)
{
    if (b == NULL || at_ms < b->last_ms) return BUTTON_EV_NONE;
    b->last_ms = at_ms;
    if (down != b->raw) {
        b->raw = down;
        b->raw_ms = at_ms;
    }
    if (at_ms - b->raw_ms >= b->config.debounce_ms) {
        if (!b->raw) {
            b->down = false;
            b->armed = true;
        } else if (!b->down) {
            b->down = true;
            b->down_ms = b->raw_ms;
            b->hold_sent = false;
            if (b->armed) return BUTTON_EV_PRESS;
        }
    }
    if (b->down && b->armed && !b->hold_sent && at_ms - b->down_ms >= b->config.hold_ms) {
        b->hold_sent = true;
        return BUTTON_EV_HOLD;
    }
    return BUTTON_EV_NONE;
}

const char *button_event_name(button_event_t ev)
{
    switch (ev) {
    case BUTTON_EV_NONE: return "NONE";
    case BUTTON_EV_PRESS: return "PRESS";
    case BUTTON_EV_HOLD: return "HOLD";
    }
    return "UNKNOWN";
}
