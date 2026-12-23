// Eye open/closed CNN (60k parameters). See eye_cnn.hpp. Ported from spikes/003-face-eye/firmware/main/eye_cnn.cpp.
// v4 (D-027): the net of v2, trained again on public pictures with drawn glasses and turned heads, then on labelled eye
// crops of this board's camera (spikes/006-yawn/training/train_eye_board.py). models/eye_state_v2.* is kept to go back.
#include "eye_cnn.hpp"
#include "crop_gray.hpp"

#include <math.h>
#include <algorithm>

#include "sdkconfig.h"
#include "dl_model_base.hpp"
#include "esp_log.h"
#include "esp_timer.h"
#include "models/eye_state_v4_testvec.h"

extern const uint8_t eye_state_espdl[] asm("_binary_eye_state_v4_espdl_start");
#if CONFIG_BRINGUP_EYE_COMPARE
extern const uint8_t eye_state_other_espdl[] asm("_binary_eye_state_v2_espdl_start");
#endif

namespace {
constexpr int N = 32;
const char *TAG = "face_eye";

} // namespace

bool EyeCnn::init()
{
    return load(eye_state_espdl);
}

bool EyeCnn::init_other()
{
#if CONFIG_BRINGUP_EYE_COMPARE
    return load(eye_state_other_espdl);
#else
    return false;
#endif
}

bool EyeCnn::load(const uint8_t *espdl)
{
    dl::Model *m = new dl::Model((const char *)espdl, fbs::MODEL_LOCATION_IN_FLASH_RODATA);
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
    face_crop::gray(rgb565, W, H, (float)ex, (float)ey, side, angle, N, m_pix);
    const float logit = run_gray(m_pix);
    return 1.0f / (1.0f + expf(-logit));
}

float EyeCnn::self_test()
{
    if (!m_ok) return -1.0f;
    float worst = 0;
    for (int i = 0; i < EYE_TV_N; i++) {
        const float logit = run_gray(EYE_TV_PIX[i]);
        const float err = fabsf(logit - EYE_TV_LOGIT[i]);
        worst = std::max(worst, err);
        ESP_LOGI(TAG, "EYE_SELFTEST i=%d label=%s logit=%.3f expected=%.3f err=%.3f ms=%.2f", i,
                 EYE_TV_LABEL[i] ? "closed" : "open", logit, EYE_TV_LOGIT[i], err, m_last_ms);
    }
    return worst;
}
