// Eye open/closed CNN (60k parameters): int8 .espdl, input 1x32x32 grey 0..1, one output logit, sigmoid = probability
// CLOSED, 5.3 ms per eye on the board. Two trainings of the same net: v2 (spike 003, public pictures) and v4 (D-027, then
// labelled crops of this camera, glasses, evening). face_eye.cpp lets both read every eye and takes the mean (D-033).
#pragma once

#include <stdint.h>

class EyeCnn {
public:
    enum Version { V2, V4 };
    static constexpr int N = 32; // side of the crop

    bool init(Version version);
    bool ok() const { return m_ok; }
    // p(closed) of one N x N grey crop, the eye in the middle, the eye line level
    float p_closed(const uint8_t *pix);
    // runs the training-time test vectors; returns the worst |logit error| (negative: not loaded)
    float self_test();
    float last_ms() const { return m_last_ms; }

private:
    bool m_ok = false;
    Version m_version = V4;
    void *m_model = nullptr; // dl::Model, opaque so this header needs no esp-dl include
    float m_last_ms = 0;
    float logit(const uint8_t *pix);
};
