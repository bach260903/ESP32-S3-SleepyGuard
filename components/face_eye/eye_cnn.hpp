// Eye open/closed CNN (v4, D-027; the net of v2, spike 003): int8 .espdl, input 1x32x32 grey 0..1,
// one output logit, sigmoid = probability CLOSED. D-004: v2 chosen (5.3 ms per eye on the board).
#pragma once

#include <stdint.h>

class EyeCnn {
public:
    bool init();        // the model of the firmware
    bool init_other();  // bench: the model before it (CONFIG_BRINGUP_EYE_COMPARE), false without that option
    bool ok() const { return m_ok; }
    // p(closed) of the eye centred at (ex, ey) in an RGB565 big-endian frame; the side x side crop is
    // rotated by `angle` (radians, eye line) so a tilted head still gives an upright eye
    float p_closed(const uint8_t *rgb565, int width, int height, int ex, int ey, float side, float angle);
    // runs the training-time test vectors; returns the worst |logit error| (negative: not loaded)
    float self_test();
    float last_ms() const { return m_last_ms; }

private:
    bool m_ok = false;
    bool load(const uint8_t *espdl);
    void *m_model = nullptr; // dl::Model, opaque so this header needs no esp-dl include
    float m_last_ms = 0;
    uint8_t m_pix[32 * 32] = {0};
    float run_gray(const uint8_t *pix32);
};
