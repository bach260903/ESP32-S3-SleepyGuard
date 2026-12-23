// Feature 004 face + eye analysis. FacePipe, the garbled-frame check and the eye crops are ported
// from spikes/003-face-eye/firmware/main/spike_main.cpp (board run 2026-12-14: face 100%, eye
// balanced accuracy 99.8% with glasses, 0 false alarms). Parameters live in main/bringup_config.h.
#include "face_eye.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <atomic>
#include <list>
#include <vector>

#include "bringup_config.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "crop_gray.hpp"
#include "eye_cnn.hpp"
#include "mouth_cnn.hpp"
#include "human_face_detect.hpp"
#include "sdkconfig.h"

namespace {

[[maybe_unused]] const char *TAG = "face_eye";
constexpr dl::image::pix_type_t PIX = dl::image::DL_IMAGE_PIX_TYPE_RGB565BE; // measured in the spike bench

inline int64_t now_us() { return esp_timer_get_time(); }
inline uint32_t now_ms32() { return (uint32_t)(esp_timer_get_time() / 1000); }

inline int luma_at(const uint8_t *buf, int w, int x, int y)
{
    const uint8_t *p = buf + (y * w + x) * 2;
    const uint16_t px = (uint16_t)((p[0] << 8) | p[1]); // big endian
    const int r = ((px >> 11) & 0x1f) << 3;
    const int g = ((px >> 5) & 0x3f) << 2;
    const int b = (px & 0x1f) << 3;
    return (77 * r + 150 * g + 29 * b) >> 8;
}

// ---------------------------------------------------------------- garbled-frame check (spike 003)
constexpr int SW = 80, SH = 60;

void small_luma(const uint8_t *buf, int w, int h, uint8_t *out)
{
    for (int v = 0; v < SH; v++) {
        for (int u = 0; u < SW; u++) out[v * SW + u] = (uint8_t)luma_at(buf, w, u * w / SW + 1, v * h / SH + 1);
    }
}

// big mean change from the previous frame, or several sharp row-to-row steps (torn or shifted rows)
bool frame_broken(const uint8_t *cur, const uint8_t *prev, bool have_prev)
{
    int jumps = 0, prev_row = -1;
    for (int v = 0; v < SH; v++) {
        int sum = 0;
        for (int u = 0; u < SW; u++) sum += cur[v * SW + u];
        const int m = sum / SW;
        if (prev_row >= 0 && abs(m - prev_row) > FRAME_BROKEN_ROW_JUMP) jumps++;
        prev_row = m;
    }
    int d = 0;
    if (have_prev) {
        int acc = 0;
        for (int i = 0; i < SW * SH; i++) acc += abs((int)cur[i] - (int)prev[i]);
        d = acc / (SW * SH);
    }
    return jumps >= FRAME_BROKEN_ROWS || d > FRAME_BROKEN_DIFF;
}

// ---------------------------------------------------------------- face pipeline (spike 003 FacePipe)
struct FaceObs {
    int mode = FACE_MODE_NONE;
    bool has_kp = false;
    float score = 0;
    int box[4] = {0, 0, 0, 0};
    int kp[10] = {0}; // left_eye, left_mouth, nose, right_eye, right_mouth (x, y)
};

class FacePipe {
public:
    FacePipe()
    {
        m_msrmnp = new human_face_detect::MSRMNP("human_face_detect_msr_s8_v1.espdl", FACE_MSR_SCORE, FACE_MSR_NMS,
                                                 "human_face_detect_mnp_s8_v1.espdl", FACE_MNP_SCORE, FACE_MNP_NMS);
        m_mnp = new human_face_detect::MNP("human_face_detect_mnp_s8_v1.espdl", FACE_MNP_SCORE, FACE_MNP_NMS);
        m_espdet = new human_face_detect::ESPDet("espdet_pico_224_224_face.espdl", FACE_ESPDET_SCORE, FACE_ESPDET_NMS);
    }

    void reset()
    {
        m_tracking = false;
        m_verify_miss = 0;
    }

    // a run on a blank image: proves the detectors load and execute (no face expected)
    bool smoke_test(const dl::image::img_t &img)
    {
        (void)m_msrmnp->run(img);
        (void)m_espdet->run(img);
        reset();
        return true;
    }

    FaceObs step(const dl::image::img_t &img)
    {
        FaceObs o;
        const uint32_t now = now_ms32();
        // periodic full detection while tracking re-anchors the box; FACE_VERIFY_MAX_MISS misses in a
        // row drop the track
        const bool verify = m_tracking && now - m_last_verify >= FACE_VERIFY_MS;
        if (!m_tracking || verify) {
            if (verify) m_last_verify = now;
            if (acquire(img, o)) {
                m_verify_miss = 0;
            } else if (verify) {
                if (++m_verify_miss >= FACE_VERIFY_MAX_MISS) m_tracking = false;
            }
        }
        if (o.mode == FACE_MODE_NONE && m_tracking) {
            std::list<dl::detect::result_t> cand;
            cand.push_back(make_candidate(m_box, FACE_TRACK_EXPAND, img));
            if (take_best(m_mnp->run(img, cand), false, o) && plausible(o) && scale_ok(o)) {
                o.mode = FACE_MODE_TRACK;
            } else {
                o = FaceObs();
                m_tracking = false;
            }
        }
        if (o.has_kp) {
            // keypoint jitter moves the eye crop off the eye: smooth the keypoints while tracking
            if (o.mode == FACE_MODE_TRACK && m_tracking) {
                for (int i = 0; i < 10; i++) {
                    m_kp_s[i] = FACE_KP_SMOOTH * o.kp[i] + (1.0f - FACE_KP_SMOOTH) * m_kp_s[i];
                    o.kp[i] = (int)lroundf(m_kp_s[i]);
                }
            } else {
                for (int i = 0; i < 10; i++) m_kp_s[i] = (float)o.kp[i];
            }
            // box size only from the full detectors: tracking through MNP must not rescale (spike runs 1-2)
            if (o.mode == FACE_MODE_MSR || o.mode == FACE_MODE_ESPDET) set_scale(o);
            place_box(o, img);
            if (!m_tracking) {
                m_tracking = true;
                m_last_verify = now;
                m_verify_miss = 0;
            }
            m_box.assign(o.box, o.box + 4);
        }
        return o;
    }

private:
    human_face_detect::MSRMNP *m_msrmnp = nullptr;
    human_face_detect::MNP *m_mnp = nullptr;
    human_face_detect::ESPDet *m_espdet = nullptr;
    bool m_tracking = false;
    std::vector<int> m_box;
    float m_size = 0;
    float m_offx = 0, m_offy = 0;
    float m_io_ratio = 0;
    float m_kp_s[10] = {0};
    uint32_t m_last_verify = 0;
    unsigned m_verify_miss = 0;

    bool acquire(const dl::image::img_t &img, FaceObs &o)
    {
        if (take_best(m_msrmnp->run(img), true, o)) {
            if (plausible(o)) {
                o.mode = FACE_MODE_MSR;
                return true;
            }
            o = FaceObs();
        }
        std::list<dl::detect::result_t> &dets = m_espdet->run(img);
        const dl::detect::result_t *big = largest(dets);
        if (big == nullptr) return false;
        std::vector<int> b = big->box; // copy: the next run() reuses the list
        std::list<dl::detect::result_t> cand;
        cand.push_back(make_candidate(b, 1.0f, img));
        if (take_best(m_mnp->run(img, cand), false, o) && plausible(o)) {
            o.mode = FACE_MODE_ESPDET;
            return true;
        }
        o = FaceObs();
        return false;
    }

    // keypoints of an upright face: eyes level and apart, mouth below
    static bool plausible(const FaceObs &o)
    {
        const float lex = (float)o.kp[0], ley = (float)o.kp[1], rex = (float)o.kp[6], rey = (float)o.kp[7];
        const float io = sqrtf((rex - lex) * (rex - lex) + (rey - ley) * (rey - ley));
        const float ey = 0.5f * (ley + rey), my = 0.5f * (o.kp[3] + o.kp[9]);
        const float em = my - ey;
        return io >= 8.0f && fabsf(rey - ley) <= 0.6f * io && em >= 0.5f * io && em <= 2.0f * io &&
               o.score >= FACE_TRACK_MIN_SCORE;
    }

    static void kp_centre(const FaceObs &o, float &cx, float &cy, float &io)
    {
        const float ex = 0.5f * (o.kp[0] + o.kp[6]), ey = 0.5f * (o.kp[1] + o.kp[7]);
        const float mx = 0.5f * (o.kp[2] + o.kp[8]), my = 0.5f * (o.kp[3] + o.kp[9]);
        cx = 0.5f * (ex + mx);
        cy = 0.5f * (ey + my);
        const float dx = (float)(o.kp[6] - o.kp[0]), dy = (float)(o.kp[7] - o.kp[1]);
        io = sqrtf(dx * dx + dy * dy);
    }

    void set_scale(const FaceObs &o)
    {
        const float w = (float)(o.box[2] - o.box[0]), h = (float)(o.box[3] - o.box[1]);
        m_size = std::max(8.0f, std::max(w, h));
        float cx, cy, io;
        kp_centre(o, cx, cy, io);
        m_offx = (0.5f * (o.box[0] + o.box[2]) - cx) / m_size;
        m_offy = (0.5f * (o.box[1] + o.box[3]) - cy) / m_size;
        m_io_ratio = io / m_size;
    }

    bool scale_ok(const FaceObs &o) const
    {
        float cx, cy, io;
        kp_centre(o, cx, cy, io);
        const float r = m_size > 0 ? io / m_size : 0.0f;
        return m_io_ratio > 0 && r >= FACE_SCALE_MIN * m_io_ratio && r <= FACE_SCALE_MAX * m_io_ratio;
    }

    void place_box(FaceObs &o, const dl::image::img_t &img) const
    {
        float cx, cy, io;
        kp_centre(o, cx, cy, io);
        cx += m_offx * m_size;
        cy += m_offy * m_size;
        o.box[0] = std::max(0, (int)(cx - m_size / 2));
        o.box[1] = std::max(0, (int)(cy - m_size / 2));
        o.box[2] = std::min((int)img.width - 1, (int)(cx + m_size / 2));
        o.box[3] = std::min((int)img.height - 1, (int)(cy + m_size / 2));
    }

    static dl::detect::result_t make_candidate(const std::vector<int> &box, float k, const dl::image::img_t &img)
    {
        const int cx = (box[0] + box[2]) / 2;
        const int cy = (box[1] + box[3]) / 2;
        const int side = (int)(std::max(box[2] - box[0], box[3] - box[1]) * k);
        dl::detect::result_t c{};
        c.category = 0;
        c.score = 1.0f;
        c.box = {cx - side / 2, cy - side / 2, cx - side / 2 + side, cy - side / 2 + side};
        c.limit_box(img.width, img.height);
        return c;
    }

    static const dl::detect::result_t *largest(const std::list<dl::detect::result_t> &res)
    {
        const dl::detect::result_t *best = nullptr;
        for (const auto &r : res) {
            if (r.box.size() >= 4 && (best == nullptr || r.box_area() > best->box_area())) best = &r;
        }
        return best;
    }

    // the driver is the largest face; five keypoints required
    static bool take_best(const std::list<dl::detect::result_t> &res, bool by_area, FaceObs &o)
    {
        const dl::detect::result_t *best = nullptr;
        for (const auto &r : res) {
            if (r.box.size() < 4 || r.keypoint.size() < 10) continue;
            if (best == nullptr || (by_area ? r.box_area() > best->box_area() : r.score > best->score)) best = &r;
        }
        if (best == nullptr) return false;
        o.has_kp = true;
        o.score = best->score;
        for (int i = 0; i < 4; i++) o.box[i] = best->box[i];
        for (int i = 0; i < 10; i++) o.kp[i] = best->keypoint[i];
        return true;
    }
};

// Feature 008: the length the eye crops are measured in: the eye distance d, or (eye line to mouth line) / RATIO
// when that is longer. A turned head shortens d but not the eyes' height; a crop by d alone cuts into the eye.
float eye_crop_size(const FaceObs &o, float d, float angle)
{
    const float dx = 0.5f * (float)(o.kp[2] + o.kp[8] - o.kp[0] - o.kp[6]);
    const float dy = 0.5f * (float)(o.kp[3] + o.kp[9] - o.kp[1] - o.kp[7]);
    const float em = cosf(angle) * dy - sinf(angle) * dx; // along the face, whatever its roll
    return std::min(FACE_EYE_CROP_MAX_GROW * d, std::max(d, em / FACE_EYE_MOUTH_RATIO));
}

FacePipe *s_pipe = nullptr;
EyeCnn s_cnn;
#if CONFIG_BRINGUP_EYE_COMPARE
EyeCnn s_other; // bench: the eye model before this one, on the same crops
#endif
MouthCnn s_mouth; // feature 006
bool s_face_ok = false;
uint8_t s_cur[SW * SH], s_prev[SW * SH];
bool s_have_prev = false;

#if CONFIG_BRINGUP_DETECT_EVAL_CAPTURE
// D-024 hand-off between the camera worker and the eval task: the worker writes only in CAP_REQUESTED,
// the eval task reads only in CAP_READY, so the buffer needs no lock
enum : int { CAP_IDLE = 0, CAP_REQUESTED = 1, CAP_READY = 2 };
std::atomic<int> s_cap_state{CAP_IDLE};
face_eye_capture_t *s_cap = nullptr; // PSRAM, allocated on the first request
#endif

} // namespace

#if CONFIG_BRINGUP_DETECT_INJECT
static int s_last_kp[10];
#endif

extern "C" void face_eye_last_keypoints(int kp[10])
{
#if CONFIG_BRINGUP_DETECT_INJECT
    memcpy(kp, s_last_kp, sizeof(s_last_kp));
#else
    memset(kp, 0, 10 * sizeof(int));
#endif
}

extern "C" void face_eye_capture_request(void)
{
#if CONFIG_BRINGUP_DETECT_EVAL_CAPTURE
    if (s_cap == nullptr) {
        s_cap = (face_eye_capture_t *)heap_caps_calloc(1, sizeof(face_eye_capture_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (s_cap == nullptr) return;
    }
    int idle = CAP_IDLE;
    s_cap_state.compare_exchange_strong(idle, CAP_REQUESTED);
#endif
}

extern "C" const face_eye_capture_t *face_eye_capture_ready(void)
{
#if CONFIG_BRINGUP_DETECT_EVAL_CAPTURE
    return s_cap_state.load() == CAP_READY ? s_cap : nullptr;
#else
    return nullptr;
#endif
}

extern "C" void face_eye_capture_release(void)
{
#if CONFIG_BRINGUP_DETECT_EVAL_CAPTURE
    int ready = CAP_READY;
    s_cap_state.compare_exchange_strong(ready, CAP_IDLE);
#endif
}

extern "C" bool face_eye_init(face_eye_status_t *status)
{
    face_eye_status_t st = {};
    const int64_t t0 = now_us();
    // ESP-DL prints notices as warnings on every model load (model copied to PSRAM, minimize()): expected
    // with SPIRAM_RODATA, keep the console's warning lines for real problems
    esp_log_level_set("FbsLoader", ESP_LOG_ERROR);
    esp_log_level_set("dl::Model", ESP_LOG_ERROR);
#if CONFIG_BRINGUP_DETECT_FAULT_MODEL_INIT
    static volatile bool load_models = false; // bench fault (T009): the load code stays compiled, skipped at run time
    ESP_LOGW(TAG, "DETECT_FAULT_SCENARIO name=MODEL_INIT (bench build: models not loaded)");
#else
    constexpr bool load_models = true;
#endif
    if (load_models) {
        s_pipe = new FacePipe();
        // blank grey QVGA frame: the detectors must load and run, and find nothing
        const size_t bytes = (size_t)BRINGUP_FRAME_WIDTH * BRINGUP_FRAME_HEIGHT * 2U;
        uint8_t *blank = (uint8_t *)heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (blank != nullptr) {
            memset(blank, 0x84, bytes);
            dl::image::img_t img = {};
            img.data = blank;
            img.width = (uint16_t)BRINGUP_FRAME_WIDTH;
            img.height = (uint16_t)BRINGUP_FRAME_HEIGHT;
            img.pix_type = PIX;
            st.face_model_ok = s_pipe->smoke_test(img);
            heap_caps_free(blank);
        }
        st.eye_model_ok = s_cnn.init();
        if (st.eye_model_ok) {
            st.selftest_worst_err = s_cnn.self_test();
            st.selftest_ok = st.selftest_worst_err >= 0.0f && st.selftest_worst_err < FACE_EYE_SELFTEST_MAX_ERR;
        }
#if CONFIG_BRINGUP_EYE_COMPARE
        ESP_LOGW(TAG, "EYE_COMPARE other_model=%s (bench build)", s_other.init_other() ? "ok" : "failed");
#endif
        if (s_mouth.init()) { // optional: decisions work without it
            st.yawn_selftest_err = s_mouth.self_test();
            st.yawn_model_ok = st.yawn_selftest_err >= 0.0f && st.yawn_selftest_err < FACE_EYE_SELFTEST_MAX_ERR;
            if (!st.yawn_model_ok) s_mouth.disable();
        }
    }
    st.load_ms = (unsigned)((now_us() - t0) / 1000);
    s_face_ok = st.face_model_ok;
    if (status != nullptr) *status = st;
    return st.face_model_ok && st.eye_model_ok && st.selftest_ok;
}

extern "C" void face_eye_reset(void)
{
    if (s_pipe != nullptr) s_pipe->reset();
    s_have_prev = false;
}

extern "C" void face_eye_analyze(const uint8_t *rgb565, unsigned width, unsigned height, face_eye_result_t *out)
{
    const int64_t t0 = now_us();
    memset(out, 0, sizeof(*out));
    out->p_yawn = -1.0f;
    out->p_other = -1.0f;
    const int W = (int)width, H = (int)height;
    small_luma(rgb565, W, H, s_cur);
    out->broken = frame_broken(s_cur, s_prev, s_have_prev);
    memcpy(s_prev, s_cur, sizeof(s_cur));
    s_have_prev = true;
#if CONFIG_BRINGUP_DETECT_FAULT_GARBLED
    {
        // bench build: frames 200..299 of every 1000 are reported garbled (fault and recovery test)
        static unsigned n = 0;
        const unsigned k = n++ % 1000U;
        out->broken = out->broken || (k >= 200U && k < 300U);
    }
#endif
    if (out->broken || !s_face_ok) {
        out->ms = (float)(now_us() - t0) / 1000.0f;
        return;
    }
    dl::image::img_t img = {};
    img.data = (void *)rgb565;
    img.width = (uint16_t)W;
    img.height = (uint16_t)H;
    img.pix_type = PIX;
    const FaceObs o = s_pipe->step(img);
#if CONFIG_BRINGUP_DETECT_INJECT
    memcpy(s_last_kp, o.kp, sizeof(s_last_kp));
#endif
    out->face = o.has_kp;
    out->mode = (uint8_t)o.mode;
    if (o.has_kp) {
        const float dx = (float)(o.kp[6] - o.kp[0]);
        const float dy = (float)(o.kp[7] - o.kp[1]);
        out->eye_dist_px = sqrtf(dx * dx + dy * dy);
        // posture: keypoints are left_eye, left_mouth, nose, right_eye, right_mouth (x, y)
        out->eye_cx = 0.5f * (float)(o.kp[0] + o.kp[6]);
        out->eye_cy = 0.5f * (float)(o.kp[1] + o.kp[7]);
        if (out->eye_dist_px > 1.0f) {
            out->pitch = ((float)o.kp[5] - out->eye_cy) / out->eye_dist_px;
            out->mouth = (0.5f * (float)(o.kp[3] + o.kp[9]) - out->eye_cy) / out->eye_dist_px;
            out->yaw = ((float)o.kp[4] - out->eye_cx) / out->eye_dist_px;
        }
        out->roll_deg = atan2f(dy, dx) * 57.29578f; // degrees
        if (s_cnn.ok() && out->eye_dist_px >= FACE_EYE_MIN_DIST_PX) {
            const float angle = atan2f(dy, dx); // head roll: rotate the crops so the eyes are level
            const float side = FACE_EYE_CROP_K * eye_crop_size(o, out->eye_dist_px, angle);
            out->p_left = s_cnn.p_closed(rgb565, W, H, o.kp[0], o.kp[1], side, angle);
            out->p_right = s_cnn.p_closed(rgb565, W, H, o.kp[6], o.kp[7], side, angle);
            out->p_closed = 0.5f * (out->p_left + out->p_right);
            out->eye_ok = true;
#if CONFIG_BRINGUP_EYE_COMPARE
            if (s_other.ok()) {
                out->p_other = 0.5f * (s_other.p_closed(rgb565, W, H, o.kp[0], o.kp[1], side, angle) +
                                       s_other.p_closed(rgb565, W, H, o.kp[6], o.kp[7], side, angle));
            }
#endif
        }
        if (s_mouth.ok() && out->eye_dist_px >= FACE_EYE_MIN_DIST_PX) {
            // feature 006: mouth crop as in train_yawn.py: below the middle of the mouth corners, along the face
            const float d = out->eye_dist_px, angle = atan2f(dy, dx);
            const float mx = 0.5f * (float)(o.kp[2] + o.kp[8]), my = 0.5f * (float)(o.kp[3] + o.kp[9]);
            const float cx = mx - sinf(angle) * FACE_MOUTH_DOWN_K * d, cy = my + cosf(angle) * FACE_MOUTH_DOWN_K * d;
            out->p_yawn = s_mouth.p_yawn(rgb565, W, H, cx, cy, FACE_MOUTH_CROP_K * d, angle);
        }
#if CONFIG_BRINGUP_DETECT_EVAL_CAPTURE
        if (s_cap_state.load() == CAP_REQUESTED && out->eye_dist_px >= FACE_EYE_MIN_DIST_PX) {
            // D-024: same centres and rotation as the model crops, 1.5 x the side at 48 px (same step)
            const float d = out->eye_dist_px, angle = atan2f(dy, dx), k = (float)FACE_CAP_N / 32.0f;
            const float side = FACE_EYE_CROP_K * d * k;
            face_crop::gray(rgb565, W, H, (float)o.kp[0], (float)o.kp[1], side, angle, FACE_CAP_N, s_cap->left);
            face_crop::gray(rgb565, W, H, (float)o.kp[6], (float)o.kp[7], side, angle, FACE_CAP_N, s_cap->right);
            const float mx = 0.5f * (float)(o.kp[2] + o.kp[8]), my = 0.5f * (float)(o.kp[3] + o.kp[9]);
            const float cx = mx - sinf(angle) * FACE_MOUTH_DOWN_K * d, cy = my + cosf(angle) * FACE_MOUTH_DOWN_K * d;
            face_crop::gray(rgb565, W, H, cx, cy, FACE_MOUTH_CROP_K * d * k, angle, FACE_CAP_N, s_cap->mouth_px);
            s_cap->at_ms = (uint64_t)(t0 / 1000);
            s_cap->eyes = true;
            s_cap->mouth = true;
            s_cap->eye_dist_px = d;
            s_cap_state.store(CAP_READY);
        }
#endif
    }
    out->ms = (float)(now_us() - t0) / 1000.0f;
}
