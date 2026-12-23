// Eye open/closed CNN (60k parameters), two trainings. See eye_cnn.hpp. Ported from spikes/003-face-eye/firmware/main.
// v2: spike 003, training/train_eye.py. v4: the same net, trained again on public pictures with drawn glasses and turned
// heads, then on labelled eye crops of this board's camera (spikes/006-yawn/training/train_eye_board.py).
#include "eye_cnn.hpp"

#include <math.h>
#include <algorithm>

#include "dl_model_base.hpp"
#include "esp_log.h"
#include "esp_timer.h"
#include "models/eye_state_v2_testvec.h"
#include "models/eye_state_v4_testvec.h"

extern const uint8_t eye_state_v2_espdl[] asm("_binary_eye_state_v2_espdl_start");
extern const uint8_t eye_state_v4_espdl[] asm("_binary_eye_state_v4_espdl_start");

namespace {
const char *TAG = "face_eye";
static_assert(EYE2_TV_SIZE == EyeCnn::N && EYE_TV_SIZE == EyeCnn::N, "test vectors of another net");
} // namespace

bool EyeCnn::init(Version version)
{
    m_version = version;
    const uint8_t *espdl = version == V2 ? eye_state_v2_espdl : eye_state_v4_espdl;
    dl::Model *m = new dl::Model((const char *)espdl, fbs::MODEL_LOCATION_IN_FLASH_RODATA);
    m->minimize();
    auto &inputs = m->get_inputs();
    if (inputs.empty() || m->get_output() == nullptr) {
        ESP_LOGE(TAG, "EYE_CNN version=v%d error=no_input_or_output", version == V2 ? 2 : 4);
        delete m;
        return false;
    }
    m_model = m;
    m_ok = true;
    return true;
}

float EyeCnn::logit(const uint8_t *pix)
{
    dl::Model *m = (dl::Model *)m_model;
    dl::TensorBase *in = m->get_inputs().begin()->second;
    const float inv = powf(2.0f, (float)-in->get_exponent()); // value = q * 2^exp
    const int64_t t0 = esp_timer_get_time();
    if (in->dtype == dl::DATA_TYPE_INT16) {
        int16_t *d = (int16_t *)in->data;
        for (int i = 0; i < N * N; i++) {
            const int q = (int)lroundf(pix[i] / 255.0f * inv);
            d[i] = (int16_t)std::min(32767, std::max(-32768, q));
        }
    } else {
        int8_t *d = (int8_t *)in->data;
        for (int i = 0; i < N * N; i++) {
            const int q = (int)lroundf(pix[i] / 255.0f * inv);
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

float EyeCnn::p_closed(const uint8_t *pix)
{
    return m_ok ? 1.0f / (1.0f + expf(-logit(pix))) : 0.0f;
}

float EyeCnn::self_test()
{
    if (!m_ok) return -1.0f;
    const bool v2 = m_version == V2;
    const int n = v2 ? EYE2_TV_N : EYE_TV_N;
    float worst = 0;
    for (int i = 0; i < n; i++) {
        const float expected = v2 ? EYE2_TV_LOGIT[i] : EYE_TV_LOGIT[i];
        const float got = logit(v2 ? EYE2_TV_PIX[i] : EYE_TV_PIX[i]);
        const float err = fabsf(got - expected);
        worst = std::max(worst, err);
        ESP_LOGI(TAG, "EYE_SELFTEST version=v%d i=%d label=%s logit=%.3f expected=%.3f err=%.3f ms=%.2f", v2 ? 2 : 4, i,
                 (v2 ? EYE2_TV_LABEL[i] : EYE_TV_LABEL[i]) ? "closed" : "open", got, expected, err, m_last_ms);
    }
    return worst;
}
