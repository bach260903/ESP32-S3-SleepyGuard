// Feature 006: yawn CNN. See mouth_cnn.hpp. Same crop as eye_cnn.cpp (crop_gray.hpp).
#include "mouth_cnn.hpp"
#include "crop_gray.hpp"

#include <math.h>
#include <algorithm>

#include "esp_log.h"
#include "esp_timer.h"

#if FACE_HAVE_YAWN_MODEL
#include "dl_model_base.hpp"
#include "models/mouth_yawn_testvec.h"
extern const uint8_t mouth_yawn_espdl[] asm("_binary_mouth_yawn_espdl_start");
#endif

namespace {
constexpr int N = 32;
const char *TAG = "face_eye";

} // namespace

bool MouthCnn::init()
{
#if FACE_HAVE_YAWN_MODEL
    dl::Model *m = new dl::Model((const char *)mouth_yawn_espdl, fbs::MODEL_LOCATION_IN_FLASH_RODATA);
    m->minimize();
    if (m->get_inputs().empty() || m->get_output() == nullptr) {
        ESP_LOGE(TAG, "YAWN_CNN error=no_input_or_output");
        delete m;
        return false;
    }
    m_model = m;
    m_ok = true;
    return true;
#else
    ESP_LOGI(TAG, "YAWN_CNN off: no models/mouth_yawn.espdl in this build");
    return false;
#endif
}

float MouthCnn::run_gray(const uint8_t *pix32)
{
#if FACE_HAVE_YAWN_MODEL
    dl::Model *m = (dl::Model *)m_model;
    dl::TensorBase *in = m->get_inputs().begin()->second;
    const float inv = powf(2.0f, (float)-in->get_exponent());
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

float MouthCnn::p_yawn(const uint8_t *rgb565, int W, int H, float cx, float cy, float side, float angle)
{
    if (!m_ok) return -1.0f;
    face_crop::gray(rgb565, W, H, cx, cy, side, angle, N, m_pix);
    const float logit = run_gray(m_pix);
    return 1.0f / (1.0f + expf(-logit));
}

float MouthCnn::self_test()
{
#if FACE_HAVE_YAWN_MODEL
    if (!m_ok) return -1.0f;
    float worst = 0;
    for (int i = 0; i < YAWN_TV_N; i++) {
        const float logit = run_gray(YAWN_TV_PIX[i]);
        const float err = fabsf(logit - YAWN_TV_LOGIT[i]);
        worst = std::max(worst, err);
        ESP_LOGI(TAG, "YAWN_SELFTEST i=%d label=%s logit=%.3f expected=%.3f err=%.3f ms=%.2f", i,
                 YAWN_TV_LABEL[i] ? "yawn" : "no_yawn", logit, YAWN_TV_LOGIT[i], err, m_last_ms);
    }
    return worst;
#else
    return -1.0f;
#endif
}
