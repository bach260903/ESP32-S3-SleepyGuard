// Eye open/closed CNN trained by training/train_eye.py (int8 .espdl, input 1x32x32 grey 0..1,
// output one logit, sigmoid = probability CLOSED). Built only when models/eye_state.espdl exists
// (SPIKE_HAVE_EYE_CNN). ASCII only.
#pragma once

#include <stdint.h>
#include "esp_camera.h"

class EyeCnn {
public:
    // which = 0: models/eye_state.espdl (newest training run), 1: models/eye_state_v2.espdl (kept for
    // side-by-side comparison on the board). Returns false when that model is not compiled in.
    bool init(int which = 0);
    bool ok() const { return m_ok; }
    // probability that the eye centred at (ex, ey) is closed; crop side in pixels; the crop is
    // rotated by `angle` (radians, eye line) so a tilted head gives an upright eye
    float p_closed(const camera_fb_t *fb, int ex, int ey, float side, float angle = 0.0f);
    // runs the generated test vectors; prints SPIKE_CNN_SELFTEST lines; returns max |logit error|
    float self_test();
    float last_ms() const { return m_last_ms; }
    const uint8_t *last_crop() const; // 32x32 grey input of the last p_closed() call (diagnostics)

private:
    bool m_ok = false;
    int m_which = 0;
    void *m_model = nullptr; // dl::Model, kept opaque so this header needs no esp-dl include
    float m_last_ms = 0;
    float run_gray(const uint8_t *pix32);
};
