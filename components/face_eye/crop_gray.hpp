// The one grey crop used by every model input (eye CNN, yawn CNN) and by the D-024 training capture:
// an n x n crop of the RGB565 big-endian frame centred at (cx, cy), `side` pixels wide, rotated by
// `angle` (radians, the eye line) so a tilted head still gives an upright crop. Bilinear sampling of the
// luma, borders clamped. The training scripts store crops of 48 px at 1.5 x the side: the step is the
// same, so the central 32 x 32 of such a crop is exactly the model input.
#pragma once

#include <math.h>
#include <stdint.h>
#include <algorithm>

namespace face_crop {

inline int luma565be(const uint8_t *buf, int w, int x, int y)
{
    const uint8_t *p = buf + (y * w + x) * 2;
    const uint16_t px = (uint16_t)((p[0] << 8) | p[1]);
    const int r = ((px >> 11) & 0x1f) << 3;
    const int g = ((px >> 5) & 0x3f) << 2;
    const int b = (px & 0x1f) << 3;
    return (77 * r + 150 * g + 29 * b) >> 8;
}

inline void gray(const uint8_t *rgb565, int W, int H, float cx, float cy, float side, float angle, int n,
                 uint8_t *out)
{
    const float step = side / n;
    const float ca = cosf(angle), sa = sinf(angle);
    for (int v = 0; v < n; v++) {
        const float dy = (v + 0.5f) * step - side / 2.0f;
        for (int u = 0; u < n; u++) {
            const float dx = (u + 0.5f) * step - side / 2.0f;
            float sx = cx + dx * ca - dy * sa - 0.5f;
            float sy = cy + dx * sa + dy * ca - 0.5f;
            sx = std::min((float)(W - 1), std::max(0.0f, sx));
            sy = std::min((float)(H - 1), std::max(0.0f, sy));
            const int ix = std::min(W - 2, (int)sx), iy = std::min(H - 2, (int)sy);
            const float fx = sx - ix, fy = sy - iy;
            const float a = luma565be(rgb565, W, ix, iy), b = luma565be(rgb565, W, ix + 1, iy);
            const float c = luma565be(rgb565, W, ix, iy + 1), d = luma565be(rgb565, W, ix + 1, iy + 1);
            const float l = (a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy;
            out[v * n + u] = (uint8_t)std::min(255.0f, std::max(0.0f, l + 0.5f));
        }
    }
}

} // namespace face_crop
