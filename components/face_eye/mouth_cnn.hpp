// Feature 006: yawn CNN (spikes/006-yawn/training/train_yawn.py): int8 .espdl, input 1x32x32 grey 0..1,
// one output logit, sigmoid = probability YAWNING (mouth wide open). Built in only when
// models/mouth_yawn.espdl exists (FACE_HAVE_YAWN_MODEL); otherwise init() returns false.
#pragma once

#include <stdint.h>

class MouthCnn {
public:
    bool init();
    bool ok() const { return m_ok; }
    void disable() { m_ok = false; } // the self-test failed: no readings instead of wrong ones
    // p(yawning) of the mouth crop centred at (cx, cy), side x side, rotated by `angle` (eye line)
    float p_yawn(const uint8_t *rgb565, int width, int height, float cx, float cy, float side, float angle);
    // training-time test vectors; worst |logit error| (negative: not loaded)
    float self_test();
    float last_ms() const { return m_last_ms; }

private:
    bool m_ok = false;
    void *m_model = nullptr;
    float m_last_ms = 0;
    uint8_t m_pix[32 * 32] = {0};
    float run_gray(const uint8_t *pix32);
};
