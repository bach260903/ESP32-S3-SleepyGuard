// Eye open/closed CNN v2. See eye_cnn.hpp. Ported from spikes/003-face-eye/firmware/main/eye_cnn.cpp.
#include "eye_cnn.hpp"

#include <math.h>
#include <algorithm>

#include "dl_model_base.hpp"
#include "esp_log.h"
#include "esp_timer.h"
#include "models/eye_state_v2_testvec.h"

extern const uint8_t eye_state_v2_espdl[] asm("_binary_eye_state_v2_espdl_start");

namespace {
constexpr int N = 32;
const char *TAG = "face_eye";

inline int luma565be(const uint8_t *buf, int w, int x, int y)
{
    const uint8_t *p = buf + (y * w + x) * 2;
    const uint16_t px = (uint16_t)((p[0] << 8) | p[1]);
    const int r = ((px >> 11) & 0x1f) << 3;
    const int g = ((px >> 5) & 0x3f) << 2;
    const int b = (px & 0x1f) << 3;
    return (77 * r + 150 * g + 29 * b) >> 8;
}
} // namespace

bool EyeCnn::init()
{
    dl::Model *m = new dl::Model((const char *)eye_state_v2_espdl, fbs::MODEL_LOCATION_IN_FLASH_RODATA);
    m->minimize();
    auto &inputs = m->get_inputs();
    if (inputs.empty() || m->get_output() == nullptr) {
        ESP_LOGE(TAG, "EYE_CNN error=no_input_or_output");
        delete m;
        return false;
    }
    m_model = m;
    m_ok = true;
    return true;
}

float EyeCnn::run_gray(const uint8_t *pix32)
{
    dl::Model *m = (dl::Model *)m_model;
    dl::TensorBase *in = m->get_inputs().begin()->second;
    const float inv = powf(2.0f, (float)-in->get_exponent()); // value = q * 2^exp
    const int64_t t0 = esp_timer_get_time();
    if (in->dtype == dl::DATA_TYPE_INT16) {
        int16_t *d = (int16_t *)in->data;
        for (int i = 0; i < N * N; i++) {
            const int q = (int)lroundf(pix32[i] / 255.0f * inv);
            d[i] = (int16_t)std::min(32767, std::max(-32768, q));
        }
    } else {
        int8_t *d = (int8_t *)in->data;
        for (int i = 0; i < N * N; i++) {
            const int q = (int)lroundf(pix32[i] / 255.0f * inv);
            d[i] = (int8_t)std::min(127, std::max(-128, q));
        }
    }
    m->run();
    dl::TensorBase *out = m->get_output();
    const float sc = powf(2.0f, (float)out->get_exponent());
    float logit;
    if (out->dtype == dl::DATA_TYPE_INT16) {
        logit = ((int16_t *)out->data)[0] * sc;
    } else if (out->dtype == dl::DATA_TYPE_FLOAT) {
        logit = ((float *)out->data)[0];
    } else {
        logit = ((int8_t *)out->data)[0] * sc;
    }
    m_last_ms = (esp_timer_get_time() - t0) / 1000.0f;
    return logit;
}

float EyeCnn::p_closed(const uint8_t *rgb565, int W, int H, int ex, int ey, float side, float angle)
{
    if (!m_ok) return 0.0f;
    const float step = side / N;
    const float ca = cosf(angle), sa = sinf(angle);
    for (int v = 0; v < N; v++) {
        const float dy = (v + 0.5f) * step - side / 2.0f;
        for (int u = 0; u < N; u++) {
            const float dx = (u + 0.5f) * step - side / 2.0f;
            float sx = ex + dx * ca - dy * sa - 0.5f;
            float sy = ey + dx * sa + dy * ca - 0.5f;
            sx = std::min((float)(W - 1), std::max(0.0f, sx));
            sy = std::min((float)(H - 1), std::max(0.0f, sy));
            const int ix = std::min(W - 2, (int)sx), iy = std::min(H - 2, (int)sy);
            const float fx = sx - ix, fy = sy - iy;
            const float a = luma565be(rgb565, W, ix, iy), b = luma565be(rgb565, W, ix + 1, iy);
            const float c = luma565be(rgb565, W, ix, iy + 1), d = luma565be(rgb565, W, ix + 1, iy + 1);
            const float l = (a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy;
            m_pix[v * N + u] = (uint8_t)std::min(255.0f, std::max(0.0f, l + 0.5f));
        }
    }
    const float logit = run_gray(m_pix);
    return 1.0f / (1.0f + expf(-logit));
}

float EyeCnn::self_test()
{
    if (!m_ok) return -1.0f;
    float worst = 0;
    for (int i = 0; i < EYE2_TV_N; i++) {
        const float logit = run_gray(EYE2_TV_PIX[i]);
        const float err = fabsf(logit - EYE2_TV_LOGIT[i]);
        worst = std::max(worst, err);
        ESP_LOGI(TAG, "EYE_SELFTEST i=%d label=%s logit=%.3f expected=%.3f err=%.3f ms=%.2f", i,
                 EYE2_TV_LABEL[i] ? "closed" : "open", logit, EYE2_TV_LOGIT[i], err, m_last_ms);
    }
    return worst;
}
