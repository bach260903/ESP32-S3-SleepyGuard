// Eye open/closed CNN on the board. See eye_cnn.hpp. ASCII only.
#include "eye_cnn.hpp"

#include <math.h>
#include <stdio.h>
#include <algorithm>
#include "esp_timer.h"

#if SPIKE_HAVE_EYE_CNN
#include "dl_model_base.hpp"
#include "models/eye_state_testvec.h"
extern const uint8_t eye_state_espdl[] asm("_binary_eye_state_espdl_start");
#endif
#if SPIKE_HAVE_EYE_CNN2
#include "models/eye_state_v2_testvec.h"
extern const uint8_t eye_state_v2_espdl[] asm("_binary_eye_state_v2_espdl_start");
#endif

namespace {
constexpr int N = 32;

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

bool EyeCnn::init(int which)
{
#if SPIKE_HAVE_EYE_CNN
    m_which = which;
    const char *data = (const char *)eye_state_espdl;
    if (which == 1) {
#if SPIKE_HAVE_EYE_CNN2
        data = (const char *)eye_state_v2_espdl;
#else
        printf("SPIKE_CNN which=1 not_built (no models/eye_state_v2.espdl)\n");
        return false;
#endif
    }
    const int64_t t0 = esp_timer_get_time();
    dl::Model *m = new dl::Model(data, fbs::MODEL_LOCATION_IN_FLASH_RODATA);
    m->minimize();
    m_model = m;
    auto &inputs = m->get_inputs();
    if (inputs.empty()) {
        printf("SPIKE_CNN error=no_input\n");
        return false;
    }
    dl::TensorBase *in = inputs.begin()->second;
    printf("SPIKE_CNN loaded which=%d ms=%.1f input_dtype=%d input_exp=%d shape=%d,%d,%d,%d\n", which,
           (esp_timer_get_time() - t0) / 1000.0, (int)in->dtype, in->get_exponent(),
           in->shape.size() > 0 ? in->shape[0] : -1, in->shape.size() > 1 ? in->shape[1] : -1,
           in->shape.size() > 2 ? in->shape[2] : -1, in->shape.size() > 3 ? in->shape[3] : -1);
    m_ok = true;
    return true;
#else
    printf("SPIKE_CNN not_built (no firmware/main/models/eye_state.espdl)\n");
    return false;
#endif
}

float EyeCnn::run_gray(const uint8_t *pix32)
{
#if SPIKE_HAVE_EYE_CNN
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
#else
    (void)pix32;
    return 0.0f;
#endif
}

static uint8_t s_pix[N * N];

const uint8_t *EyeCnn::last_crop() const
{
    return s_pix;
}

float EyeCnn::p_closed(const camera_fb_t *fb, int ex, int ey, float side, float angle)
{
    if (!m_ok) return 0.0f;
    uint8_t *pix = s_pix;
    const int W = (int)fb->width, H = (int)fb->height;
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
            const float a = luma565be(fb->buf, W, ix, iy), b = luma565be(fb->buf, W, ix + 1, iy);
            const float c = luma565be(fb->buf, W, ix, iy + 1), d = luma565be(fb->buf, W, ix + 1, iy + 1);
            const float l = (a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy;
            pix[v * N + u] = (uint8_t)std::min(255.0f, std::max(0.0f, l + 0.5f));
        }
    }
    const float logit = run_gray(pix);
    return 1.0f / (1.0f + expf(-logit));
}

float EyeCnn::self_test()
{
#if SPIKE_HAVE_EYE_CNN
    if (!m_ok) return -1.0f;
    int n = EYE_TV_N;
    const int8_t *lab = EYE_TV_LABEL;
    const float *want = EYE_TV_LOGIT;
    const uint8_t(*pix)[EYE_TV_SIZE * EYE_TV_SIZE] = EYE_TV_PIX;
#if SPIKE_HAVE_EYE_CNN2
    if (m_which == 1) {
        n = EYE2_TV_N;
        lab = EYE2_TV_LABEL;
        want = EYE2_TV_LOGIT;
        pix = EYE2_TV_PIX;
    }
#endif
    float worst = 0;
    for (int i = 0; i < n; i++) {
        const float logit = run_gray(pix[i]);
        const float err = fabsf(logit - want[i]);
        worst = std::max(worst, err);
        printf("SPIKE_CNN_SELFTEST which=%d i=%d label=%s logit=%.3f expected=%.3f err=%.3f ms=%.2f\n", m_which, i,
               lab[i] ? "closed" : "open", logit, want[i], err, m_last_ms);
    }
    printf("SPIKE_CNN_SELFTEST which=%d worst_err=%.3f result=%s\n", m_which, worst, worst < 0.5f ? "PASS" : "CHECK");
    return worst;
#else
    return -1.0f;
#endif
}
