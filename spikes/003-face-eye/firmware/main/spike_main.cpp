// Spike 003: face + eye on ESP32-S3 + OV3660, ideas taken from the reference project
// phuongproduc/Driver-Drowsiness-Detection-ESP32-S3-N16R8 and applied to our problem:
//   1. camera A/B: production preset vs driver default vs brightness+1/saturation-2
//   2. face tracking: MNP around the last box, re-acquire with MSR+MNP then ESPDet 0.3
//   3. eye open/closed from the eye patch, calibrated per person with beep cues
//   4. closed-eye timer + hysteresis + PERCLOS (eye_logic.c)
// AIM mode (spike_config.h): LED on GPIO3 lights when a face is seen, to point the camera.
// Prints numbers only. No image is stored or sent (D-009). No WiFi. ASCII only.
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include <list>
#include <vector>
#include <algorithm>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "esp_heap_caps.h"
#include "esp_camera.h"
#include "esp_attr.h"
#include "driver/gpio.h"
#include "driver/ledc.h"
#include "human_face_detect.hpp"
#include "spike_config.h"
#include "eye_logic.h"
#include "eye_cnn.hpp"

namespace {

constexpr dl::image::pix_type_t PIX = dl::image::DL_IMAGE_PIX_TYPE_RGB565BE; // measured in the bench

inline int64_t now_us() { return esp_timer_get_time(); }
inline uint32_t now_ms() { return (uint32_t)(esp_timer_get_time() / 1000); }

// Board speaker on GPIO2 (feature 002: two-wire speaker, PWM about 2 kHz made it sound).
// LEDC timer 1 / channel 1: timer 0 / channel 0 drive the camera XCLK.
bool g_buzzer_ok = false;

void buzzer_init()
{
    ledc_timer_config_t t = {};
    t.speed_mode = LEDC_LOW_SPEED_MODE;
    t.duty_resolution = LEDC_TIMER_10_BIT;
    t.timer_num = LEDC_TIMER_1;
    t.freq_hz = SPIKE_BUZZER_HZ;
    t.clk_cfg = LEDC_AUTO_CLK;
    ledc_channel_config_t c = {};
    c.gpio_num = SPIKE_BUZZER_GPIO;
    c.speed_mode = LEDC_LOW_SPEED_MODE;
    c.channel = LEDC_CHANNEL_1;
    c.intr_type = LEDC_INTR_DISABLE;
    c.timer_sel = LEDC_TIMER_1;
    c.duty = 0;
    c.hpoint = 0;
    g_buzzer_ok = ledc_timer_config(&t) == ESP_OK && ledc_channel_config(&c) == ESP_OK;
    printf("SPIKE_BUZZER gpio=%d hz=%d ok=%d\n", SPIKE_BUZZER_GPIO, SPIKE_BUZZER_HZ, g_buzzer_ok ? 1 : 0);
}

void buzzer_beeps(int n)
{
    if (!g_buzzer_ok) return;
    for (int i = 0; i < n; i++) {
        ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, SPIKE_BUZZER_DUTY);
        ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1);
        vTaskDelay(pdMS_TO_TICKS(SPIKE_BEEP_ON_MS));
        ledc_set_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1, 0);
        ledc_update_duty(LEDC_LOW_SPEED_MODE, LEDC_CHANNEL_1);
        vTaskDelay(pdMS_TO_TICKS(SPIKE_BEEP_OFF_MS));
    }
}

// Cue for the person in front of the camera: `beeps` beeps on the board speaker, and the
// PC capture script shows the text in its window (and beeps on the PC too).
void say(int beeps, const char *text)
{
    printf("SPIKE_SAY %d %s\n", beeps, text);
    buzzer_beeps(beeps);
}

// ---------------------------------------------------------------- camera
enum CamVariant {
    CAM_PROD = 0, CAM_DEFAULT = 1, CAM_DEFAULT_REF = 2, CAM_PROD_REF = 3, CAM_PROD_AEM1 = 4, CAM_DEFAULT_AEM1 = 5,
    CAM_COUNT = 6
};
// Variants tried in phase 1. The production timing preset (2x binning, HTS/VTS) is QVGA only.
// The preset garbles frames once the AI pipeline runs (any XCLK, tuning 2026-12-09 22:17), so only
// driver-default timings at SPIKE_XCLK_HZ (16 MHz) are tried.
// Phase 1 compares camera setups; the one with keypoints within 2 points of the best and the highest
// fps wins, and any setup with more than SPIKE_CAM_MAX_BAD_PCT garbled frames is rejected.
// 2026-12-10: copy mode (DMA into internal SRAM, psram_dma 0) kept every config clean under AI load,
// the preset included; the driver-default 16 MHz with PSRAM DMA is the proven fallback.
struct CamCase {
    int variant;
    int xclk;
    int psram_dma;
    const char *name;
};
const CamCase CAM_TEST[] = {
    {CAM_DEFAULT, 16000000, 1, "default16_psramdma"},
    {CAM_PROD, 20000000, 0, "preset20_copy"},
};
constexpr int CAM_TEST_N = sizeof(CAM_TEST) / sizeof(CAM_TEST[0]);
const char *cam_name(int v)
{
    switch (v) {
    case CAM_PROD: return "prod";
    case CAM_DEFAULT: return "default";
    case CAM_DEFAULT_REF: return "default_ref";
    case CAM_PROD_REF: return "prod_ref";
    case CAM_PROD_AEM1: return "prod_ae-1";
    default: return "default_ae-1";
    }
}

int g_frame_size = -1; // set by the size sweep, -1 = SPIKE_FRAME_VGA
int g_xclk_hz = SPIKE_XCLK_HZ;
// Camera DMA straight into the PSRAM frame buffer (driver default with CONFIG_CAMERA_PSRAM_DMA) or into
// internal SRAM ping-pong buffers copied by the camera task (overflows are then detected: FB-OVF).
int g_psram_dma = SPIKE_CAM_PSRAM_DMA;
extern "C" void cam_set_psram_mode(bool enable); // esp32-camera driver/cam_hal.c

bool camera_start(int variant)
{
    camera_config_t c = {};
    c.pin_pwdn = -1;
    c.pin_reset = -1;
    c.pin_xclk = 15;
    c.pin_sccb_sda = 4;
    c.pin_sccb_scl = 5;
    c.pin_d0 = 11;
    c.pin_d1 = 9;
    c.pin_d2 = 8;
    c.pin_d3 = 10;
    c.pin_d4 = 12;
    c.pin_d5 = 18;
    c.pin_d6 = 17;
    c.pin_d7 = 16;
    c.pin_vsync = 6;
    c.pin_href = 7;
    c.pin_pclk = 13;
    c.xclk_freq_hz = g_xclk_hz;
    c.ledc_timer = LEDC_TIMER_0;
    c.ledc_channel = LEDC_CHANNEL_0;
    c.pixel_format = PIXFORMAT_RGB565;
    c.frame_size = g_frame_size >= 0 ? (framesize_t)g_frame_size : (SPIKE_FRAME_VGA ? FRAMESIZE_VGA : FRAMESIZE_QVGA);
    c.jpeg_quality = 12;
    c.fb_count = 2;
    c.fb_location = CAMERA_FB_IN_PSRAM;
    // GRAB_WHEN_EMPTY as in the production firmware (D-004): with GRAB_LATEST and slow frames the
    // top rows of the VGA frames we hold came out garbled in the DIAG run of 2026-12-09.
    c.grab_mode = SPIKE_GRAB_LATEST ? CAMERA_GRAB_LATEST : CAMERA_GRAB_WHEN_EMPTY;
    cam_set_psram_mode(g_psram_dma != 0);
    const esp_err_t err = esp_camera_init(&c);
    sensor_t *s = err == ESP_OK ? esp_camera_sensor_get() : NULL;
    if (err != ESP_OK || s == NULL) {
        printf("SPIKE_CAMERA variant=%s init_failed err=0x%x\n", cam_name(variant), (unsigned)err);
        return false;
    }
    int e = 0;
    if (variant == CAM_PROD || variant == CAM_PROD_REF || variant == CAM_PROD_AEM1) {
        // production timing preset (full-field QVGA, about 29.6 FPS), same as the bench
        // LEDC makes XCLK from 160 MHz with an integer divider: 24 MHz requested gives 26.67 MHz
        s->xclk_freq_hz = c.xclk_freq_hz == 24000000 ? 160000000U / 6U : (uint32_t)c.xclk_freq_hz;
        e = s->set_pll(s, 0, 16, 1, 0, 2, 0, 1, 6) || s->set_reg(s, 0x3814, 0xff, 0x31) ||
            s->set_reg(s, 0x3815, 0xff, 0x31) || s->set_reg(s, 0x380c, 0xffff, 2300) ||
            s->set_reg(s, 0x380e, 0xffff, 783);
    }
    if (variant == CAM_DEFAULT_REF || variant == CAM_PROD_REF) {
        // reference project tuning for OV3660
        e = e || s->set_brightness(s, 1) || s->set_saturation(s, -2);
    }
    if (variant == CAM_PROD_AEM1 || variant == CAM_DEFAULT_AEM1) {
        // one step less exposure: fewer burnt-out reflections on spectacle lenses
        e = e || s->set_ae_level(s, -1);
    }
    printf("SPIKE_CAMERA variant=%s ok pid=0x%x tune_error=%d frame_size=%d xclk=%d psram_dma=%d\n",
           cam_name(variant), (unsigned)s->id.PID, e, (int)c.frame_size, c.xclk_freq_hz, g_psram_dma);
    const int64_t t0 = now_us();
    while (now_us() - t0 < (int64_t)SPIKE_CAM_SETTLE_MS * 1000) {
        camera_fb_t *fb = esp_camera_fb_get();
        if (fb) esp_camera_fb_return(fb);
    }
    return true;
}

inline int luma_at(const uint8_t *buf, int w, int x, int y)
{
    const uint8_t *p = buf + (y * w + x) * 2;
    const uint16_t px = (uint16_t)((p[0] << 8) | p[1]); // big endian
    const int r = ((px >> 11) & 0x1f) << 3;
    const int g = ((px >> 5) & 0x3f) << 2;
    const int b = (px & 0x1f) << 3;
    return (77 * r + 150 * g + 29 * b) >> 8;
}

struct FrameLight {
    float mean;
    float dark_pct;
    float bright_pct;
};

FrameLight frame_light(const camera_fb_t *fb)
{
    FrameLight f = {0, 0, 0};
    unsigned n = 0, sum = 0, dark = 0, bright = 0;
    const int st = std::max(4, (int)fb->width / 80);
    for (int y = 0; y < (int)fb->height; y += st) {
        for (int x = 0; x < (int)fb->width; x += st) {
            const int l = luma_at(fb->buf, fb->width, x, y);
            sum += l;
            dark += l < 20;
            bright += l > 240;
            n++;
        }
    }
    if (n) {
        f.mean = (float)sum / n;
        f.dark_pct = 100.0f * dark / n;
        f.bright_pct = 100.0f * bright / n;
    }
    return f;
}

// ---------------------------------------------------------------- face pipeline
enum FaceMode { MODE_NONE = 0, MODE_TRACK = 1, MODE_MSR = 2, MODE_ESPDET = 3 };

struct FaceObs {
    int mode = MODE_NONE;
    bool has_kp = false;
    bool espdet_no_kp = false; // ESPDet saw a face but MNP rejected it
    float score = 0;
    int box[4] = {0, 0, 0, 0};
    int kp[10] = {0};
    float ms = 0;
};

class FacePipe {
public:
    FacePipe()
    {
        m_msrmnp = new human_face_detect::MSRMNP("human_face_detect_msr_s8_v1.espdl", SPIKE_MSR_SCORE, SPIKE_MSR_NMS,
                                                 "human_face_detect_mnp_s8_v1.espdl", SPIKE_MNP_SCORE, SPIKE_MNP_NMS);
        m_mnp = new human_face_detect::MNP("human_face_detect_mnp_s8_v1.espdl", SPIKE_MNP_SCORE, SPIKE_MNP_NMS);
        m_espdet = new human_face_detect::ESPDet("espdet_pico_224_224_face.espdl", SPIKE_ESPDET_SCORE, SPIKE_ESPDET_NMS);
    }

    void reset()
    {
        m_tracking = false;
        m_verify_miss = 0;
    }

    // counters since the last call, for the per-second log
    unsigned take_verify_miss() { unsigned v = m_cnt_verify_miss; m_cnt_verify_miss = 0; return v; }
    unsigned take_rejected() { unsigned v = m_cnt_rejected; m_cnt_rejected = 0; return v; }
    unsigned take_lost() { unsigned v = m_cnt_lost; m_cnt_lost = 0; return v; }

    FaceObs step(const dl::image::img_t &img)
    {
        FaceObs o;
        const int64_t t0 = now_us();
        const uint32_t now = now_ms();
        // Periodic full detection while tracking: re-anchors the box and catches a track that
        // stays on an empty background. One missed full detection is tolerated (the full
        // detectors miss faces the tracker still holds); SPIKE_VERIFY_MAX_MISS in a row drop it.
        const bool verify = m_tracking && now - m_last_verify >= SPIKE_VERIFY_MS;
        if (!m_tracking || verify) {
            if (verify) m_last_verify = now;
            if (acquire(img, o)) {
                m_verify_miss = 0;
            } else if (verify) {
                m_cnt_verify_miss++;
                if (++m_verify_miss >= SPIKE_VERIFY_MAX_MISS) {
                    m_tracking = false;
                    m_cnt_lost++;
                }
            }
        }
        if (o.mode == MODE_NONE && m_tracking) {
            std::list<dl::detect::result_t> cand;
            cand.push_back(make_candidate(m_box, SPIKE_TRACK_EXPAND, img));
            if (take_best(m_mnp->run(img, cand), false, o) && plausible(o) && scale_ok(o)) {
                o.mode = MODE_TRACK;
            } else {
                o = FaceObs();
                m_tracking = false;
                m_cnt_lost++;
            }
        }
        if (o.has_kp) {
            // Keypoint jitter moved the eye crop off the eye: smooth the keypoints while tracking.
            if (o.mode == MODE_TRACK && m_tracking) {
                for (int i = 0; i < 10; i++) {
                    m_kp_s[i] = SPIKE_KP_SMOOTH * o.kp[i] + (1.0f - SPIKE_KP_SMOOTH) * m_kp_s[i];
                    o.kp[i] = (int)lroundf(m_kp_s[i]);
                }
            } else {
                for (int i = 0; i < 10; i++) m_kp_s[i] = (float)o.kp[i];
            }
            // Box SIZE comes only from the full detectors; tracking moves the box with the
            // keypoints but never rescales it. Run 1 (MNP box fed back x1.15) grew until it
            // filled the image; run 2 (size from keypoints) shrank from about 38 to 8 px eye
            // distance within ten frames. Both were scale feedback loops through MNP.
            if (o.mode == MODE_MSR || o.mode == MODE_ESPDET) set_scale(o);
            place_box(o, img);
            if (!m_tracking) {
                m_tracking = true;
                m_last_verify = now;
                m_verify_miss = 0;
            }
            m_box.assign(o.box, o.box + 4);
        }
        o.ms = (float)(now_us() - t0) / 1000.0f;
        return o;
    }

private:
    human_face_detect::MSRMNP *m_msrmnp = nullptr;
    human_face_detect::MNP *m_mnp = nullptr;
    human_face_detect::ESPDet *m_espdet = nullptr;
    bool m_tracking = false;
    std::vector<int> m_box;
    float m_size = 0;              // face box side from the last full detection (MSR or ESPDet)
    float m_offx = 0, m_offy = 0;  // detector box centre minus keypoint centre, in units of m_size
    float m_io_ratio = 0;          // eye distance / m_size at the last full detection
    float m_kp_s[10] = {0};        // smoothed keypoints while tracking
    uint32_t m_last_verify = 0;
    unsigned m_verify_miss = 0;
    unsigned m_cnt_verify_miss = 0, m_cnt_rejected = 0, m_cnt_lost = 0;

    bool acquire(const dl::image::img_t &img, FaceObs &o)
    {
        if (take_best(m_msrmnp->run(img), true, o)) {
            if (plausible(o)) {
                o.mode = MODE_MSR;
                return true;
            }
            o = FaceObs();
        }
        std::list<dl::detect::result_t> &dets = m_espdet->run(img);
        const dl::detect::result_t *big = largest(dets);
        if (big == NULL) return false;
        std::vector<int> b = big->box; // copy: the next run() reuses the list
        std::list<dl::detect::result_t> cand;
        cand.push_back(make_candidate(b, 1.0f, img));
        if (take_best(m_mnp->run(img, cand), false, o) && plausible(o)) {
            o.mode = MODE_ESPDET;
            return true;
        }
        o = FaceObs();
        o.espdet_no_kp = true;
        return false;
    }

    // Rejects keypoint sets that cannot be an upright face (eyes level and apart, mouth below).
    bool plausible(const FaceObs &o)
    {
        const float lex = (float)o.kp[0], ley = (float)o.kp[1], rex = (float)o.kp[6], rey = (float)o.kp[7];
        const float io = sqrtf((rex - lex) * (rex - lex) + (rey - ley) * (rey - ley));
        const float ey = 0.5f * (ley + rey), my = 0.5f * (o.kp[3] + o.kp[9]);
        const float em = my - ey;
        const bool ok = io >= 8.0f && fabsf(rey - ley) <= 0.6f * io && em >= 0.5f * io && em <= 2.0f * io &&
                        o.score >= SPIKE_TRACK_MIN_SCORE;
        if (!ok) m_cnt_rejected++;
        return ok;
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

    // after a full detection: remember the box size and where the box sits relative to the keypoints
    void set_scale(const FaceObs &o)
    {
        const float w = (float)(o.box[2] - o.box[0]), h = (float)(o.box[3] - o.box[1]);
        m_size = std::max(w, h);
        if (m_size < 8.0f) m_size = 8.0f;
        float cx, cy, io;
        kp_centre(o, cx, cy, io);
        m_offx = (0.5f * (o.box[0] + o.box[2]) - cx) / m_size;
        m_offy = (0.5f * (o.box[1] + o.box[3]) - cy) / m_size;
        m_io_ratio = io / m_size;
    }

    // tracked eye distance must stay near the ratio seen at the last full detection
    bool scale_ok(const FaceObs &o)
    {
        float cx, cy, io;
        kp_centre(o, cx, cy, io);
        const float r = m_size > 0 ? io / m_size : 0.0f;
        const bool ok = m_io_ratio > 0 && r >= SPIKE_SCALE_MIN * m_io_ratio && r <= SPIKE_SCALE_MAX * m_io_ratio;
        if (!ok) m_cnt_rejected++;
        return ok;
    }

    // square box of the remembered size, centred where the keypoints say the face is
    void place_box(FaceObs &o, const dl::image::img_t &img)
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
        const dl::detect::result_t *best = NULL;
        for (const auto &r : res) {
            if (r.box.size() >= 4 && (best == NULL || r.box_area() > best->box_area())) best = &r;
        }
        return best;
    }

    // largest face (reference project: the driver is the biggest face) with 5 keypoints
    static bool take_best(const std::list<dl::detect::result_t> &res, bool by_area, FaceObs &o)
    {
        const dl::detect::result_t *best = NULL;
        for (const auto &r : res) {
            if (r.box.size() < 4 || r.keypoint.size() < 10) continue;
            if (best == NULL || (by_area ? r.box_area() > best->box_area() : r.score > best->score)) best = &r;
        }
        if (best == NULL) return false;
        o.has_kp = true;
        o.score = best->score;
        for (int i = 0; i < 4; i++) o.box[i] = best->box[i];
        for (int i = 0; i < 10; i++) o.kp[i] = best->keypoint[i];
        return true;
    }
};

EyeCnn g_cnn;  // drives the alarm (SPIKE_CNN_PRIMARY)
EyeCnn g_cnn2; // the other model, logged side by side for comparison (shadow, no effect on decisions)

// ---------------------------------------------------------------- eye features
// keypoint order (esp-dl): left_eye, left_mouth, nose, right_eye, right_mouth
struct EyeSide {
    float f[EYE_FEAT_COUNT] = {0};
    float glare = 0;      // fraction of near-white pixels in the robust patch
    int frame_rows = 0;   // full-width dark rows left out (spectacle frame)
    bool readable = false;
};

struct EyeObs {
    bool ok = false;      // face with keypoints, eyes far enough apart, at least one eye readable
    float dist = 0;
    int pw = 0, ph = 0, phr = 0;
    EyeSide l, r;
    float avg[EYE_FEAT_COUNT] = {0}; // mean of the readable eyes
    float glare = 0;      // mean glare of both eyes, for the logs
    float cnn_ms = 0;
    float angle = 0;      // eye-line angle in radians
    float sh[2] = {-1, -1}; // shadow model p(closed) left, right (-1 = not run)
};

// raw features: every pixel of a w x h patch
void raw_features(const camera_fb_t *fb, int ex, int ey, int w, int h, float out[3])
{
    static uint8_t lum[64 * 64];
    int x0 = ex - w / 2, y0 = ey - h / 2;
    x0 = std::max(0, std::min(x0, (int)fb->width - w));
    y0 = std::max(0, std::min(y0, (int)fb->height - h));
    unsigned hist[256] = {0};
    double sum = 0, sum2 = 0;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            const int l = luma_at(fb->buf, fb->width, x0 + x, y0 + y);
            lum[y * w + x] = (uint8_t)l;
            hist[l]++;
            sum += l;
            sum2 += (double)l * l;
        }
    }
    const int n = w * h;
    const double mean = sum / n;
    const double var = std::max(0.0, sum2 / n - mean * mean);
    double vg = 0;
    for (int y = 1; y < h; y++) {
        for (int x = 0; x < w; x++) vg += abs((int)lum[y * w + x] - (int)lum[(y - 1) * w + x]);
    }
    vg /= (double)(w * (h - 1));
    int p90 = 255;
    for (int acc = 0, v = 0; v < 256; v++) {
        acc += hist[v];
        if (acc >= (n * 9) / 10) {
            p90 = v;
            break;
        }
    }
    const int dark_lim = (p90 * 55) / 100;
    int dark = 0;
    for (int v = 0; v < dark_lim && v < 256; v++) dark += hist[v];
    const double m = std::max(mean, 1.0);
    out[0] = (float)(sqrt(var) / m);
    out[1] = (float)(vg / m);
    out[2] = (float)dark / n;
}

// robust features for glasses: glare pixels and full-width dark rows (frame rims) are left out
void robust_features(const camera_fb_t *fb, int ex, int ey, int w, int h, EyeSide &side)
{
    static uint8_t lum[64 * 64];
    static uint8_t keep_row[64];
    int x0 = ex - w / 2, y0 = ey - h / 2;
    x0 = std::max(0, std::min(x0, (int)fb->width - w));
    y0 = std::max(0, std::min(y0, (int)fb->height - h));
    unsigned hist[256] = {0};
    int glare = 0;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            const int l = luma_at(fb->buf, fb->width, x0 + x, y0 + y);
            lum[y * w + x] = (uint8_t)l;
            if (l >= SPIKE_GLARE_LUMA) {
                glare++;
            } else {
                hist[l]++;
            }
        }
    }
    const int n_all = w * h;
    side.glare = (float)glare / n_all;
    const int n_ok = n_all - glare;
    if (n_ok < n_all / 3) { // mostly glare: nothing to measure
        side.readable = false;
        return;
    }
    int p90 = 255;
    for (int acc = 0, v = 0; v < 256; v++) {
        acc += hist[v];
        if (acc >= (n_ok * 9) / 10) {
            p90 = v;
            break;
        }
    }
    const int dark_lim = (p90 * 55) / 100;
    side.frame_rows = 0;
    for (int y = 0; y < h; y++) {
        int dark = 0;
        for (int x = 0; x < w; x++) dark += lum[y * w + x] < dark_lim;
        keep_row[y] = dark < (int)(SPIKE_FRAME_ROW_FRAC * w);
        side.frame_rows += !keep_row[y];
    }
    double sum = 0, sum2 = 0;
    int n = 0, dark = 0;
    for (int y = 0; y < h; y++) {
        if (!keep_row[y]) continue;
        for (int x = 0; x < w; x++) {
            const int l = lum[y * w + x];
            if (l >= SPIKE_GLARE_LUMA) continue;
            sum += l;
            sum2 += (double)l * l;
            dark += l < dark_lim;
            n++;
        }
    }
    double vg = 0;
    int nvg = 0;
    for (int y = 1; y < h; y++) {
        if (!keep_row[y] || !keep_row[y - 1]) continue;
        for (int x = 0; x < w; x++) {
            const int a = lum[y * w + x], b = lum[(y - 1) * w + x];
            if (a >= SPIKE_GLARE_LUMA || b >= SPIKE_GLARE_LUMA) continue;
            vg += abs(a - b);
            nvg++;
        }
    }
    if (n < 8 || nvg < 4) {
        side.readable = false;
        return;
    }
    const double mean = sum / n;
    const double var = std::max(0.0, sum2 / n - mean * mean);
    const double m = std::max(mean, 1.0);
    side.f[EYE_FEAT_STD_R] = (float)(sqrt(var) / m);
    side.f[EYE_FEAT_VGRAD_R] = (float)(vg / nvg / m);
    side.f[EYE_FEAT_DARK_R] = (float)dark / n;
    side.readable = side.glare <= SPIKE_GLARE_MAX;
}

EyeObs eye_obs(const camera_fb_t *fb, const FaceObs &f)
{
    EyeObs e;
    if (!f.has_kp) return e;
    const float dx = (float)(f.kp[6] - f.kp[0]);
    const float dy = (float)(f.kp[7] - f.kp[1]);
    e.dist = sqrtf(dx * dx + dy * dy);
    if (e.dist < SPIKE_EYE_MIN_DIST_PX) return e;
    e.pw = std::min(64, std::max(6, (int)(SPIKE_EYE_PATCH_W * e.dist)));
    e.ph = std::min(64, std::max(4, (int)(SPIKE_EYE_PATCH_H * e.dist)));
    e.phr = std::min(64, std::max(4, (int)(SPIKE_EYE_PATCH_H_R * e.dist)));
    EyeSide *sides[2] = {&e.l, &e.r};
    const int ex[2] = {f.kp[0], f.kp[6]}, ey[2] = {f.kp[1], f.kp[7]};
    int readable = 0;
    for (int k = 0; k < 2; k++) {
        raw_features(fb, ex[k], ey[k], e.pw, e.ph, sides[k]->f);
        robust_features(fb, ex[k], ey[k], e.pw, e.phr, *sides[k]);
        readable += sides[k]->readable;
    }
    e.glare = 0.5f * (e.l.glare + e.r.glare);
    if (g_cnn.ok()) {
        const float side = SPIKE_EYE_CROP_K * e.dist;
        e.angle = atan2f(dy, dx); // head roll: rotate the crops so the eyes are level
        e.l.f[EYE_FEAT_CNN] = g_cnn.p_closed(fb, ex[0], ey[0], side, e.angle);
        e.r.f[EYE_FEAT_CNN] = g_cnn.p_closed(fb, ex[1], ey[1], side, e.angle);
        e.avg[EYE_FEAT_CNN] = 0.5f * (e.l.f[EYE_FEAT_CNN] + e.r.f[EYE_FEAT_CNN]);
        e.cnn_ms = g_cnn.last_ms();
        if (g_cnn2.ok()) {
            e.sh[0] = g_cnn2.p_closed(fb, ex[0], ey[0], side, e.angle);
            e.sh[1] = g_cnn2.p_closed(fb, ex[1], ey[1], side, e.angle);
        }
    }
    // use the readable eyes only: glare usually hits one lens, the other eye still tells
    for (int i = 0; i < EYE_FEAT_CNN; i++) {
        float acc = 0;
        for (int k = 0; k < 2; k++) {
            if (sides[k]->readable) acc += sides[k]->f[i];
        }
        e.avg[i] = readable ? acc / readable : 0.0f;
    }
    e.ok = readable > 0 || g_cnn.ok(); // the CNN copes with glare, it needs no readable patch
    return e;
}

// ---------------------------------------------------------------- phase 1: camera A/B
void small_luma(const camera_fb_t *fb, uint8_t *out80x60); // defined with the camera tuning mode

// garbled-frame check on an 80x60 luma copy: big jump from the previous frame, or several sharp
// row-to-row steps (torn / shifted rows). Returns true when the frame looks broken.
bool frame_broken(const uint8_t *cur, const uint8_t *prev, bool have_prev)
{
    int jumps = 0, prev_row = -1;
    for (int v = 0; v < 60; v++) {
        int sum = 0;
        for (int u = 0; u < 80; u++) sum += cur[v * 80 + u];
        const int m = sum / 80;
        if (prev_row >= 0 && abs(m - prev_row) > SPIKE_TUNE_ROW_JUMP) jumps++;
        prev_row = m;
    }
    int d = 0;
    if (have_prev) {
        int acc = 0;
        for (int i = 0; i < 80 * 60; i++) acc += abs((int)cur[i] - (int)prev[i]);
        d = acc / (80 * 60);
    }
    return jumps >= 3 || d > SPIKE_TUNE_DIFF;
}

struct CamResult {
    unsigned bad = 0; // frames that look garbled (frame_broken)
    unsigned frames = 0, kp = 0, track = 0, msr = 0, espdet = 0, espdet_no_kp = 0, eye_ok = 0;
    double ms_sum = 0, ms_track = 0, ms_acq = 0, luma = 0, dark = 0, bright = 0, dist = 0, glare = 0, side = 0, side2 = 0;
    unsigned face_kp = 0;
    float seconds = 0;
};

[[maybe_unused]] CamResult run_camera_variant(FacePipe &pipe, int v)
{
    CamResult r;
    pipe.reset();
    const int64_t t0 = now_us();
    int64_t sec_t = t0;
    unsigned sec_frames = 0, sec_kp = 0;
    while (now_us() - t0 < (int64_t)SPIKE_CAM_PHASE_S * 1000000LL) {
        camera_fb_t *fb = esp_camera_fb_get();
        if (fb == NULL) {
            vTaskDelay(1);
            continue;
        }
        dl::image::img_t img = {};
        img.data = fb->buf;
        img.width = (uint16_t)fb->width;
        img.height = (uint16_t)fb->height;
        img.pix_type = PIX;
        const FaceObs o = pipe.step(img);
        const EyeObs e = eye_obs(fb, o);
        const FrameLight L = frame_light(fb);
        static uint8_t cur[80 * 60], prev[80 * 60];
        small_luma(fb, cur);
        r.bad += frame_broken(cur, prev, r.frames > 0);
        memcpy(prev, cur, sizeof(cur));
        esp_camera_fb_return(fb);

        r.frames++;
        sec_frames++;
        r.ms_sum += o.ms;
        r.luma += L.mean;
        r.dark += L.dark_pct;
        r.bright += L.bright_pct;
        if (o.mode == MODE_TRACK) {
            r.track++;
            r.ms_track += o.ms;
        } else {
            r.ms_acq += o.ms;
        }
        r.msr += o.mode == MODE_MSR;
        r.espdet += o.mode == MODE_ESPDET;
        r.espdet_no_kp += o.espdet_no_kp;
        if (o.has_kp) {
            r.kp++;
            sec_kp++;
        }
        if (e.ok) {
            r.eye_ok++;
            r.dist += e.dist;
        }
        if (o.has_kp && e.dist >= SPIKE_EYE_MIN_DIST_PX) {
            r.face_kp++;
            r.glare += e.glare;
            const double sd = (double)(o.box[2] - o.box[0]);
            r.side += sd;
            r.side2 += sd * sd;
        }
        if (now_us() - sec_t >= 1000000LL) {
            printf("SPIKE_CAMSEC v=%s frames=%u kp=%u luma=%.0f\n", cam_name(v), sec_frames, sec_kp, L.mean);
            sec_t = now_us();
            sec_frames = sec_kp = 0;
        }
        vTaskDelay(1);
    }
    r.seconds = (float)(now_us() - t0) / 1e6f;
    const unsigned acq = r.frames - r.track;
    printf("SPIKE_CAM_BAD v=%s bad=%u bad_pct=%.1f\n", cam_name(v), r.bad, r.frames ? 100.0 * r.bad / r.frames : 0.0);
    printf("SPIKE_CAM v=%s frames=%u fps=%.1f kp_pct=%.1f track_pct=%.1f msr=%u espdet=%u espdet_no_kp=%u "
           "eye_ok_pct=%.1f eye_dist_px=%.1f ms_mean=%.1f ms_track=%.1f ms_acq=%.1f luma=%.1f dark_pct=%.1f "
           "bright_pct=%.1f eye_glare_pct=%.1f box_side=%.1f box_side_sd=%.1f\n",
           cam_name(v), r.frames, r.frames / r.seconds, r.frames ? 100.0 * r.kp / r.frames : 0.0,
           r.frames ? 100.0 * r.track / r.frames : 0.0, r.msr, r.espdet, r.espdet_no_kp,
           r.frames ? 100.0 * r.eye_ok / r.frames : 0.0, r.eye_ok ? r.dist / r.eye_ok : 0.0,
           r.frames ? r.ms_sum / r.frames : 0.0, r.track ? r.ms_track / r.track : 0.0, acq ? r.ms_acq / acq : 0.0,
           r.frames ? r.luma / r.frames : 0.0, r.frames ? r.dark / r.frames : 0.0,
           r.frames ? r.bright / r.frames : 0.0, r.face_kp ? 100.0 * r.glare / r.face_kp : 0.0,
           r.face_kp ? r.side / r.face_kp : 0.0,
           r.face_kp > 1 ? sqrt(std::max(0.0, r.side2 / r.face_kp - (r.side / r.face_kp) * (r.side / r.face_kp))) : 0.0);
    return r;
}

// ---------------------------------------------------------------- phase 2: guided eye calibration
struct Segment {
    int closed;
    int seconds;
};
const Segment SEGMENTS[] = {{0, 8}, {1, 6}, {0, 6}, {1, 6}, {0, 6}};

[[maybe_unused]] bool run_calibration(FacePipe &pipe, eye_model_t &model)
{
    eye_calib_t calib;
    eye_calib_reset(&calib);
    pipe.reset();
    say(3, "HIEU CHUAN MAT: nhin thang vao camera. 1 bip = MO mat, 2 bip = NHAM mat. Bat dau sau 3 giay.");
    vTaskDelay(pdMS_TO_TICKS(3000));
    int seg_idx = 0;
    for (const Segment &sg : SEGMENTS) {
        say(sg.closed ? 2 : 1, sg.closed ? "NHAM MAT" : "MO MAT");
        const int64_t t0 = now_us();
        while (now_us() - t0 < (int64_t)sg.seconds * 1000000LL) {
            camera_fb_t *fb = esp_camera_fb_get();
            if (fb == NULL) {
                vTaskDelay(1);
                continue;
            }
            dl::image::img_t img = {};
            img.data = fb->buf;
            img.width = (uint16_t)fb->width;
            img.height = (uint16_t)fb->height;
            img.pix_type = PIX;
            const FaceObs o = pipe.step(img);
            const EyeObs e = eye_obs(fb, o);
            esp_camera_fb_return(fb);
            const uint32_t t = (uint32_t)((now_us() - t0) / 1000);
            const bool use = e.ok && t >= SPIKE_SEG_SETTLE_MS;
            if (use) eye_calib_add(&calib, sg.closed, e.avg);
            printf("SPIKE_EYE seg=%d lab=%c t=%u mode=%d use=%d sc=%.2f d=%.1f pw=%d ph=%d "
                   "L=%.3f,%.3f,%.3f,%.3f,%.3f,%.3f R=%.3f,%.3f,%.3f,%.3f,%.3f,%.3f "
                   "gl=%.2f,%.2f fr=%d,%d rd=%d,%d cnn=%.3f,%.3f sh=%.3f,%.3f cnn_ms=%.2f ms=%.1f\n",
                   seg_idx, sg.closed ? 'C' : 'O', (unsigned)t, o.mode, use ? 1 : 0, o.score, e.dist, e.pw, e.ph,
                   e.l.f[0], e.l.f[1], e.l.f[2], e.l.f[3], e.l.f[4], e.l.f[5], e.r.f[0], e.r.f[1], e.r.f[2],
                   e.r.f[3], e.r.f[4], e.r.f[5], e.l.glare, e.r.glare, e.l.frame_rows, e.r.frame_rows,
                   e.l.readable ? 1 : 0, e.r.readable ? 1 : 0, e.l.f[EYE_FEAT_CNN], e.r.f[EYE_FEAT_CNN],
                   e.sh[0], e.sh[1], e.cnn_ms, o.ms);
            vTaskDelay(1);
        }
        seg_idx++;
    }
    say(3, "Xong hieu chuan. Nghi vai giay, mo mat binh thuong.");
    for (int i = 0; i < EYE_FEAT_COUNT; i++) {
        printf("SPIKE_FEAT name=%s open_n=%.0f open_mean=%.4f open_sd=%.4f closed_n=%.0f closed_mean=%.4f closed_sd=%.4f\n",
               eye_feat_name(i), calib.open[i].n, calib.open[i].mean, eye_stat_sd(&calib.open[i]), calib.closed[i].n,
               calib.closed[i].mean, eye_stat_sd(&calib.closed[i]));
    }
    const int ok = eye_calib_pick(&calib, SPIKE_CALIB_MIN_SAMPLES, SPIKE_HYST_FRAC, &model);
    printf("SPIKE_CALIB ok=%d feat=%s thr=%.4f hyst=%.4f closed_below=%d sep=%.2f mu_open=%.4f mu_closed=%.4f\n", ok,
           eye_feat_name(model.feat), model.thr, model.hyst, model.closed_below, model.sep, model.mu_open,
           model.mu_closed);
    return ok;
}

// ---------------------------------------------------------------- phase 3: free run with expected labels
struct Cue {
    int at_s;
    int kind; // CUE_OPEN, CUE_CLOSED or CUE_BLINK
};
enum { CUE_OPEN = 0, CUE_CLOSED = 1, CUE_BLINK = 2 };
// Slow, predictable schedule (2026-12-09: the old 3 s / 1 s closures came too fast after calibration).
// Each closure lasts 4 s (alarm expected after about 1.5 s), with 14 s of open eyes between them; the
// screen warns SPIKE_CUE_WARN_S before every change. The blink segment replaces the old 1 s closure on
// cue: natural blinking must never raise an alarm.
const Cue CUES[] = {{0, CUE_OPEN},  {12, CUE_CLOSED}, {16, CUE_OPEN}, {30, CUE_CLOSED},
                    {34, CUE_OPEN}, {48, CUE_BLINK},  {56, CUE_OPEN}};
constexpr int CUE_N = sizeof(CUES) / sizeof(CUES[0]);

const char *cue_name(int kind)
{
    return kind == CUE_CLOSED ? "C" : (kind == CUE_BLINK ? "B" : "O");
}

[[maybe_unused]] void run_free(FacePipe &pipe, const eye_model_t &model)
{
    const drowsy_params_t p = {SPIKE_SUSPECT_MS, SPIKE_ALARM_MS,      SPIKE_REOPEN_MS,    SPIKE_FACE_GRACE_MS,
                               SPIKE_NO_FACE_MS, SPIKE_PERCLOS_WARN, SPIKE_PERCLOS_MIN_MS};
    drowsy_t d;
    drowsy_init(&d, &p, &model);
    pipe.reset();
    say(3, "CHAY THU khoang 70 giay: nhin thang camera, chop mat tu nhien. 2 lan NHAM MAT, moi lan giu 4 giay, "
           "cach nhau 14 giay; man hinh bao truoc 3 giay. 2 bip = nham, 1 bip = mo.");
    vTaskDelay(pdMS_TO_TICKS(SPIKE_FREE_INTRO_MS));
    const int64_t t0 = now_us();
    int cue = 0, warned = 0;
    int expected = CUE_OPEN;
    drowsy_state_t last = DROWSY_NO_FACE;
    unsigned frames = 0;
    while (now_us() - t0 < (int64_t)SPIKE_FREE_RUN_S * 1000000LL) {
        const uint32_t t = (uint32_t)((now_us() - t0) / 1000);
        // heads-up on screen (no beep) before the next closure or blink segment
        if (warned <= cue && cue < CUE_N && CUES[cue].kind != CUE_OPEN &&
            t + SPIKE_CUE_WARN_S * 1000u >= (uint32_t)CUES[cue].at_s * 1000u) {
            say(0, CUES[cue].kind == CUE_CLOSED ? "Chuan bi: 3 giay nua NHAM MAT, giu 4 giay"
                                                : "Chuan bi: 3 giay nua CHOP MAT nhanh vai lan");
            warned = cue + 1;
        }
        while (cue < CUE_N && t >= (uint32_t)CUES[cue].at_s * 1000u) {
            expected = CUES[cue].kind;
            if (CUES[cue].at_s > 0) {
                if (expected == CUE_CLOSED) say(2, "NHAM MAT (giu 4 giay)");
                else if (expected == CUE_BLINK) say(3, "CHOP MAT nhanh vai lan trong 8 giay, khong nham lau");
                else say(1, "MO MAT, nhin camera");
            }
            cue++;
        }
        camera_fb_t *fb = esp_camera_fb_get();
        if (fb == NULL) {
            vTaskDelay(1);
            continue;
        }
        dl::image::img_t img = {};
        img.data = fb->buf;
        img.width = (uint16_t)fb->width;
        img.height = (uint16_t)fb->height;
        img.pix_type = PIX;
        const FaceObs o = pipe.step(img);
        const EyeObs e = eye_obs(fb, o);
        esp_camera_fb_return(fb);
        const float v = e.ok ? e.avg[model.feat] : 0.0f;
        const drowsy_state_t s = drowsy_update(&d, now_ms(), e.ok, v);
        frames++;
        // head pitch proxy for nod detection (data first): nose and mouth height below the eye line,
        // in eye distances; both shrink when the head tips forward
        float pit = 0.0f, mou = 0.0f, ey = 0.0f;
        if (o.has_kp) {
            const float eym = 0.5f * (o.kp[1] + o.kp[7]);
            const float ed = hypotf((float)(o.kp[6] - o.kp[0]), (float)(o.kp[7] - o.kp[1]));
            if (ed > 1.0f) {
                pit = (o.kp[5] - eym) / ed;
                mou = (0.5f * (o.kp[3] + o.kp[9]) - eym) / ed;
                ey = eym;
            }
        }
        printf("SPIKE_RUN t=%u exp=%s ok=%d face=%d mode=%d v=%.4f pc=%.3f gl=%.2f closed=%d cms=%u st=%s perclos=%.2f "
               "pit=%.2f mou=%.2f ey=%.0f sh=%.3f ms=%.1f\n",
               (unsigned)t, cue_name(expected), e.ok ? 1 : 0, o.has_kp ? 1 : 0, o.mode, v, e.avg[EYE_FEAT_CNN], e.glare,
               d.eye_closed,
               (unsigned)drowsy_closed_ms(&d, now_ms()), drowsy_state_name(s), drowsy_perclos(&d), pit, mou, ey,
               e.sh[0] >= 0 ? 0.5f * (e.sh[0] + e.sh[1]) : -1.0f, o.ms);
        if (s != last) {
            printf("SPIKE_STATE t=%u from=%s to=%s exp=%s\n", (unsigned)t, drowsy_state_name(last),
                   drowsy_state_name(s), cue_name(expected));
            last = s;
        }
        vTaskDelay(1);
    }
    printf("SPIKE_FREE frames=%u fps=%.1f perclos=%.2f\n", frames, frames / (float)SPIKE_FREE_RUN_S,
           drowsy_perclos(&d));
}

// ---------------------------------------------------------------- AIM mode: LED shows the face
void led_init()
{
    gpio_config_t io = {};
    io.pin_bit_mask = 1ULL << SPIKE_LED_GPIO;
    io.mode = GPIO_MODE_OUTPUT;
    gpio_config(&io);
    gpio_set_level((gpio_num_t)SPIKE_LED_GPIO, !SPIKE_LED_ON_LEVEL);
}

void led_set(bool on)
{
    gpio_set_level((gpio_num_t)SPIKE_LED_GPIO, on ? SPIKE_LED_ON_LEVEL : !SPIKE_LED_ON_LEVEL);
}

[[maybe_unused, noreturn]] void run_aim(FacePipe &pipe)
{
    led_init();
    if (!camera_start(CAM_DEFAULT)) {
        printf("SPIKE_ERROR camera not available\nSPIKE_DONE\n");
        for (;;) { // error pattern: 3 short blinks every 2 s
            for (int i = 0; i < 3; i++) {
                led_set(true);
                vTaskDelay(pdMS_TO_TICKS(100));
                led_set(false);
                vTaskDelay(pdMS_TO_TICKS(150));
            }
            vTaskDelay(pdMS_TO_TICKS(1250));
        }
    }
    say(3, "CHE DO CANH CAMERA: LED SANG DUNG = thay mat, o giua, du gan. LED NHAY NHANH = thay mat nhung lech hoac xa. "
           "LED TAT = khong thay mat. Xoay camera cho toi khi LED sang dung.");
    pipe.reset();
    const uint32_t start = now_ms();
    uint32_t last_seen = 0, last_good = 0, sec_t = start;
    bool seen_ever = false, good_ever = false, done_sent = false;
    unsigned sec_frames = 0, sec_face = 0;
    float last_cx = -1, last_cy = -1, last_dist = 0, sec_score = 0, last_side = 0;
    for (;;) {
        uint32_t now = now_ms();
        camera_fb_t *fb = esp_camera_fb_get();
        if (fb == NULL) {
            vTaskDelay(1);
            continue;
        }
        dl::image::img_t img = {};
        img.data = fb->buf;
        img.width = (uint16_t)fb->width;
        img.height = (uint16_t)fb->height;
        img.pix_type = PIX;
        const FaceObs o = pipe.step(img);
        const int W = (int)fb->width, H = (int)fb->height;
        esp_camera_fb_return(fb);
        now = now_ms();
        sec_frames++;
        if (o.has_kp) {
            sec_face++;
            seen_ever = true;
            last_seen = now;
            const float dx = (float)(o.kp[6] - o.kp[0]);
            const float dy = (float)(o.kp[7] - o.kp[1]);
            last_dist = sqrtf(dx * dx + dy * dy);
            sec_score += o.score;
            last_side = (float)(o.box[2] - o.box[0]);
            last_cx = 0.5f * (o.box[0] + o.box[2]);
            last_cy = 0.5f * (o.box[1] + o.box[3]);
            const bool centred = fabsf(last_cx - W / 2.0f) <= SPIKE_AIM_CENTER_FRAC * W &&
                                 fabsf(last_cy - H / 2.0f) <= SPIKE_AIM_CENTER_FRAC * H;
            if (centred && last_dist >= SPIKE_AIM_GOOD_DIST_PX * W / 320.0f) {
                good_ever = true;
                last_good = now;
            }
        }
        const bool seen = seen_ever && now - last_seen <= SPIKE_AIM_HOLD_MS;
        const bool good = good_ever && now - last_good <= SPIKE_AIM_HOLD_MS;
        if (good) {
            led_set(true);
        } else if (seen) {
            led_set(((now / 125) & 1) != 0); // 4 Hz blink
        } else {
            led_set(false);
        }
        if (now - sec_t >= 1000) {
            const char *hint = "NO_FACE";
            if (seen) {
                if (last_dist < SPIKE_AIM_GOOD_DIST_PX * W / 320.0f) hint = "TOO_FAR";
                else if (last_cx < W * (0.5f - SPIKE_AIM_CENTER_FRAC)) hint = "FACE_AT_LEFT_OF_IMAGE";
                else if (last_cx > W * (0.5f + SPIKE_AIM_CENTER_FRAC)) hint = "FACE_AT_RIGHT_OF_IMAGE";
                else if (last_cy < H * (0.5f - SPIKE_AIM_CENTER_FRAC)) hint = "FACE_AT_TOP_OF_IMAGE";
                else if (last_cy > H * (0.5f + SPIKE_AIM_CENTER_FRAC)) hint = "FACE_AT_BOTTOM_OF_IMAGE";
                else hint = "OK";
            }
            printf("SPIKE_AIM t=%u fps=%u face_pct=%.0f cx=%.0f cy=%.0f side=%.0f eye_dist=%.0f score=%.2f "
                   "verify_miss=%u rejected=%u lost=%u led=%s hint=%s\n",
                   (unsigned)((now - start) / 1000), sec_frames, sec_frames ? 100.0 * sec_face / sec_frames : 0.0,
                   seen ? last_cx : -1.0f, seen ? last_cy : -1.0f, seen ? last_side : 0.0f, seen ? last_dist : 0.0f,
                   sec_face ? sec_score / sec_face : 0.0f, pipe.take_verify_miss(), pipe.take_rejected(),
                   pipe.take_lost(), good ? "ON" : (seen ? "BLINK" : "OFF"), hint);
            sec_t = now;
            sec_frames = sec_face = 0;
            sec_score = 0;
        }
        if (!done_sent && now - start >= 300000) {
            printf("SPIKE_DONE aim mode keeps running, LED still active\n"); // lets the PC capture stop
            done_sent = true;
        }
        vTaskDelay(1);
    }
}

// ---------------------------------------------------------------- full test state across restarts
// esp_camera_deinit() followed by a new init crashed (StoreProhibited) on this board, so every
// camera variant runs in its own boot; results survive esp_restart() in RTC memory.
constexpr uint32_t RUN_MAGIC = 0x5A1E0003u;
[[maybe_unused]] RTC_NOINIT_ATTR uint32_t s_magic;
[[maybe_unused]] RTC_NOINIT_ATTR uint32_t s_stage;
[[maybe_unused]] RTC_NOINIT_ATTR float s_kp[CAM_COUNT];
[[maybe_unused]] RTC_NOINIT_ATTR float s_fps[CAM_COUNT];
[[maybe_unused]] RTC_NOINIT_ATTR float s_bad[CAM_COUNT];
static_assert(CAM_TEST_N <= CAM_COUNT, "phase-1 results are stored per test case");

// ---------------------------------------------------------------- DIAG mode (D-016, temporary)
// Sends the exact 32x32 eye crops the CNN sees and a 64x64 grey face thumbnail as hex text over
// USB serial, for a short labelled run. Nothing is stored on the board. ASCII only.
void hex_append(char *&p, const uint8_t *v, int n)
{
    static const char *hx = "0123456789abcdef";
    for (int i = 0; i < n; i++) {
        *p++ = hx[v[i] >> 4];
        *p++ = hx[v[i] & 15];
    }
}

void face_thumb(const camera_fb_t *fb, const FaceObs &o, uint8_t *out64, int &fx0, int &fy0, int &fside)
{
    const int cx = (o.box[0] + o.box[2]) / 2, cy = (o.box[1] + o.box[3]) / 2;
    fside = (int)(std::max(o.box[2] - o.box[0], o.box[3] - o.box[1]) * 1.3f);
    if (fside < 16) fside = 16;
    fx0 = cx - fside / 2;
    fy0 = cy - fside / 2;
    for (int v = 0; v < 64; v++) {
        for (int u = 0; u < 64; u++) {
            int x = fx0 + (u * fside) / 64, y = fy0 + (v * fside) / 64;
            x = std::max(0, std::min((int)fb->width - 1, x));
            y = std::max(0, std::min((int)fb->height - 1, y));
            out64[v * 64 + u] = (uint8_t)luma_at(fb->buf, fb->width, x, y);
        }
    }
}

[[maybe_unused]] void run_diag(FacePipe &pipe)
{
    static char line[2 * (32 * 32 * 2 + 64 * 64) + 512];
    static uint8_t lc[32 * 32], rc[32 * 32], face[64 * 64];
    if (!camera_start(SPIKE_DIAG_CAMERA)) {
        printf("SPIKE_ERROR camera\nSPIKE_DONE\n");
        return;
    }
    say(3, "CHAN DOAN: nhin thang camera. 1 bip = MO mat, 2 bip = NHAM mat.");
    vTaskDelay(pdMS_TO_TICKS(3000));
    const Segment segs[] = {{0, 8}, {1, 8}, {0, 6}, {1, 6}};
    int seg_idx = 0;
    for (const Segment &sg : segs) {
        say(sg.closed ? 2 : 1, sg.closed ? "NHAM MAT" : "MO MAT");
        const int64_t t0 = now_us();
        int64_t last_dump = 0, last_full = 0;
        while (now_us() - t0 < (int64_t)sg.seconds * 1000000LL) {
            camera_fb_t *fb = esp_camera_fb_get();
            if (fb == NULL) {
                vTaskDelay(1);
                continue;
            }
            dl::image::img_t img = {};
            img.data = fb->buf;
            img.width = (uint16_t)fb->width;
            img.height = (uint16_t)fb->height;
            img.pix_type = PIX;
            const FaceObs o = pipe.step(img);
            const EyeObs e = eye_obs(fb, o);
            const int64_t now = now_us();
            if (now - last_full >= 1500000LL) {
                // whole frame, 160x120 grey: shows framing and any garbled rows
                last_full = now;
                static uint8_t full[160 * 120];
                for (int v = 0; v < 120; v++) {
                    for (int u = 0; u < 160; u++) {
                        full[v * 160 + u] = (uint8_t)luma_at(fb->buf, fb->width, u * (int)fb->width / 160,
                                                             v * (int)fb->height / 120);
                    }
                }
                static char fl[2 * 160 * 120 + 128];
                char *q = fl;
                q += sprintf(q, "SPIKE_FULL seg=%d lab=%c W=%d H=%d has_face=%d box=%d,%d,%d,%d P=", seg_idx,
                             sg.closed ? 'C' : 'O', (int)fb->width, (int)fb->height, o.has_kp ? 1 : 0, o.box[0],
                             o.box[1], o.box[2], o.box[3]);
                hex_append(q, full, sizeof(full));
                *q++ = '\n';
                *q = 0;
                fputs(fl, stdout);
            }
            if (e.ok && g_cnn.ok() && now - last_dump >= SPIKE_DIAG_PERIOD_MS * 1000LL && now - t0 >= 1000000LL) {
                last_dump = now;
                const float side = SPIKE_EYE_CROP_K * e.dist;
                const float pl = g_cnn.p_closed(fb, o.kp[0], o.kp[1], side, e.angle);
                memcpy(lc, g_cnn.last_crop(), sizeof(lc));
                const float pr = g_cnn.p_closed(fb, o.kp[6], o.kp[7], side, e.angle);
                memcpy(rc, g_cnn.last_crop(), sizeof(rc));
                int fx0, fy0, fside;
                face_thumb(fb, o, face, fx0, fy0, fside);
                char *p = line;
                p += sprintf(p, "SPIKE_CROP seg=%d lab=%c t=%u mode=%d sc=%.2f roll=%.0f W=%d H=%d d=%.1f side=%.1f pl=%.3f pr=%.3f "
                                "box=%d,%d,%d,%d kp=%d,%d,%d,%d,%d,%d,%d,%d,%d,%d face=%d,%d,%d L=",
                             seg_idx, sg.closed ? 'C' : 'O', (unsigned)((now - t0) / 1000), o.mode, o.score,
                             e.angle * 57.2958f, (int)fb->width,
                             (int)fb->height, e.dist, side, pl, pr, o.box[0], o.box[1], o.box[2], o.box[3], o.kp[0],
                             o.kp[1], o.kp[2], o.kp[3], o.kp[4], o.kp[5], o.kp[6], o.kp[7], o.kp[8], o.kp[9], fx0, fy0,
                             fside);
                hex_append(p, lc, sizeof(lc));
                p += sprintf(p, " R=");
                hex_append(p, rc, sizeof(rc));
                p += sprintf(p, " F=");
                hex_append(p, face, sizeof(face));
                *p++ = '\n';
                *p = 0;
                fputs(line, stdout);
            }
            esp_camera_fb_return(fb);
            vTaskDelay(1);
        }
        seg_idx++;
    }
    say(3, "XONG chan doan.");
    printf("SPIKE_DONE\n");
}

// ---------------------------------------------------------------- DIAG size sweep (D-016)
// One frame size per boot (camera re-init crashes): fps, face rate, eye distance, whole-frame
// thumbnails and eye crops, so frame sizes can be compared for garbled rows and eye detail.
struct SizeCase {
    int fs;
    int xclk;
    int variant;
    const char *name;
};
// 2026-12-09 11:50: every frame clean at 12 MHz, garbled frames at 24 MHz (320x240 and 640x480),
// so the camera link has a timing margin problem. Find the fastest clean setting.
const SizeCase SIZES[] = {{FRAMESIZE_QVGA, 24000000, CAM_PROD, "320x240@prod_preset"},
                          {FRAMESIZE_QVGA, 16000000, CAM_DEFAULT_REF, "320x240@16MHz"},
                          {FRAMESIZE_VGA, 16000000, CAM_DEFAULT_REF, "640x480@16MHz"},
                          {FRAMESIZE_VGA, 20000000, CAM_DEFAULT_REF, "640x480@20MHz"}};
constexpr int SIZES_N = sizeof(SIZES) / sizeof(SIZES[0]);
constexpr uint32_t SWEEP_MAGIC = 0x5A1E0D16u;
[[maybe_unused]] RTC_NOINIT_ATTR uint32_t s_sweep_magic;
[[maybe_unused]] RTC_NOINIT_ATTR uint32_t s_sweep_stage;

void dump_full(const camera_fb_t *fb, const char *tag, const FaceObs &o)
{
    static uint8_t full[160 * 120];
    static char fl[2 * 160 * 120 + 160];
    for (int v = 0; v < 120; v++) {
        for (int u = 0; u < 160; u++) {
            full[v * 160 + u] = (uint8_t)luma_at(fb->buf, fb->width, u * (int)fb->width / 160, v * (int)fb->height / 120);
        }
    }
    char *q = fl;
    q += sprintf(q, "SPIKE_FULL size=%s W=%d H=%d has_face=%d box=%d,%d,%d,%d P=", tag, (int)fb->width, (int)fb->height,
                 o.has_kp ? 1 : 0, o.box[0], o.box[1], o.box[2], o.box[3]);
    hex_append(q, full, sizeof(full));
    *q++ = '\n';
    *q = 0;
    fputs(fl, stdout);
}

void dump_crop(const camera_fb_t *fb, const char *tag, const FaceObs &o, const EyeObs &e)
{
    static char line[2 * (32 * 32 * 2 + 64 * 64) + 512];
    static uint8_t lc[32 * 32], rc[32 * 32], face[64 * 64];
    const float side = SPIKE_EYE_CROP_K * e.dist;
    const float pl = g_cnn.p_closed(fb, o.kp[0], o.kp[1], side, e.angle);
    memcpy(lc, g_cnn.last_crop(), sizeof(lc));
    const float pr = g_cnn.p_closed(fb, o.kp[6], o.kp[7], side, e.angle);
    memcpy(rc, g_cnn.last_crop(), sizeof(rc));
    int fx0, fy0, fside;
    face_thumb(fb, o, face, fx0, fy0, fside);
    char *p = line;
    p += sprintf(p, "SPIKE_CROP size=%s lab=O mode=%d sc=%.2f roll=%.0f W=%d H=%d d=%.1f side=%.1f pl=%.3f pr=%.3f "
                    "box=%d,%d,%d,%d kp=%d,%d,%d,%d,%d,%d,%d,%d,%d,%d face=%d,%d,%d L=",
                 tag, o.mode, o.score, e.angle * 57.2958f, (int)fb->width, (int)fb->height, e.dist, side, pl, pr,
                 o.box[0], o.box[1], o.box[2], o.box[3], o.kp[0], o.kp[1], o.kp[2], o.kp[3], o.kp[4], o.kp[5],
                 o.kp[6], o.kp[7], o.kp[8], o.kp[9], fx0, fy0, fside);
    hex_append(p, lc, sizeof(lc));
    p += sprintf(p, " R=");
    hex_append(p, rc, sizeof(rc));
    p += sprintf(p, " F=");
    hex_append(p, face, sizeof(face));
    *p++ = '\n';
    *p = 0;
    fputs(line, stdout);
}

[[maybe_unused]] void run_size_sweep(FacePipe &pipe)
{
    const bool fresh = esp_reset_reason() != ESP_RST_SW || s_sweep_magic != SWEEP_MAGIC || s_sweep_stage >= SIZES_N;
    if (fresh) {
        s_sweep_magic = SWEEP_MAGIC;
        s_sweep_stage = 0;
        say(3, "THU KICH THUOC ANH: ngoi yen, mo mat, nhin thang camera (khoang 45 giay, board tu khoi dong lai).");
        vTaskDelay(pdMS_TO_TICKS(3000));
    }
    const SizeCase &sc = SIZES[s_sweep_stage];
    g_frame_size = sc.fs;
    g_xclk_hz = sc.xclk;
    if (camera_start(sc.variant)) {
        pipe.reset();
        const int64_t t0 = now_us();
        int64_t last_full = 0, last_crop = 0;
        unsigned frames = 0, kp = 0;
        double dsum = 0, ms = 0;
        while (now_us() - t0 < (int64_t)SPIKE_SWEEP_S * 1000000LL) {
            camera_fb_t *fb = esp_camera_fb_get();
            if (fb == NULL) {
                vTaskDelay(1);
                continue;
            }
            dl::image::img_t img = {};
            img.data = fb->buf;
            img.width = (uint16_t)fb->width;
            img.height = (uint16_t)fb->height;
            img.pix_type = PIX;
            const FaceObs o = pipe.step(img);
            const EyeObs e = eye_obs(fb, o);
            frames++;
            ms += o.ms;
            if (o.has_kp) {
                kp++;
                dsum += e.dist;
            }
            const int64_t now = now_us();
            if (now - last_full >= 2000000LL) {
                last_full = now;
                dump_full(fb, sc.name, o);
            }
            if (e.ok && g_cnn.ok() && now - last_crop >= 1000000LL) {
                last_crop = now;
                dump_crop(fb, sc.name, o, e);
            }
            esp_camera_fb_return(fb);
            vTaskDelay(1);
        }
        const float secs = (now_us() - t0) / 1e6f;
        printf("SPIKE_SIZE size=%s frames=%u fps=%.1f kp_pct=%.1f eye_dist=%.1f ms_mean=%.1f\n", sc.name, frames,
               frames / secs, frames ? 100.0f * kp / frames : 0.0f, kp ? dsum / kp : 0.0, frames ? ms / frames : 0.0);
    }
    s_sweep_stage = s_sweep_stage + 1;
    if (s_sweep_stage < SIZES_N) {
        fflush(stdout);
        vTaskDelay(pdMS_TO_TICKS(100));
        esp_restart();
    }
    s_sweep_magic = 0;
    say(3, "XONG thu kich thuoc anh.");
    printf("SPIKE_DONE\n");
}

// ---------------------------------------------------------------- SNAP mode (D-016, on request)
// Sends a few whole frames as raw RGB565 hex so the person can see the real image quality.
const SizeCase SNAPS[] = {{FRAMESIZE_QVGA, 16000000, CAM_DEFAULT, "320x240@16MHz default"},
                          {FRAMESIZE_QVGA, 16000000, CAM_DEFAULT_REF, "320x240@16MHz default_ref"}};
constexpr int SNAPS_N = sizeof(SNAPS) / sizeof(SNAPS[0]);
constexpr uint32_t SNAP_MAGIC = 0x5A1E5A40u;
[[maybe_unused]] RTC_NOINIT_ATTR uint32_t s_snap_magic;
[[maybe_unused]] RTC_NOINIT_ATTR uint32_t s_snap_stage;

[[maybe_unused]] void run_snap()
{
    const bool fresh = esp_reset_reason() != ESP_RST_SW || s_snap_magic != SNAP_MAGIC || s_snap_stage >= SNAPS_N;
    if (fresh) {
        s_snap_magic = SNAP_MAGIC;
        s_snap_stage = 0;
        say(3, "CHUP ANH: ngoi yen nhin camera.");
        vTaskDelay(pdMS_TO_TICKS(2000));
    }
    const SizeCase &sc = SNAPS[s_snap_stage];
    g_frame_size = sc.fs;
    g_xclk_hz = sc.xclk;
    if (camera_start(sc.variant)) {
        static char chunk[2 * 1024 + 4];
        for (int i = 0; i < SPIKE_SNAP_N; i++) {
            vTaskDelay(pdMS_TO_TICKS(1500));
            camera_fb_t *fb = esp_camera_fb_get();
            if (fb == NULL) continue;
            printf("SPIKE_SNAP size=%s i=%d W=%d H=%d len=%u D=", sc.name, i, (int)fb->width, (int)fb->height,
                   (unsigned)fb->len);
            for (size_t off = 0; off < fb->len; off += 1024) {
                const int n = (int)std::min((size_t)1024, fb->len - off);
                char *p = chunk;
                hex_append(p, fb->buf + off, n);
                *p = 0;
                fputs(chunk, stdout);
            }
            fputs("\n", stdout);
            fflush(stdout);
            esp_camera_fb_return(fb);
        }
    }
    s_snap_stage = s_snap_stage + 1;
    if (s_snap_stage < SNAPS_N) {
        vTaskDelay(pdMS_TO_TICKS(200));
        esp_restart();
    }
    s_snap_magic = 0;
    say(3, "XONG chup anh.");
    printf("SPIKE_DONE\n");
}

// ---------------------------------------------------------------- camera tuning sweep (D-016)
// Measures fps and garbled frames for timing presets at low camera clocks. A frame counts as
// garbled when it differs a lot from the previous one (static scene) or its row means jump.
struct TuneCase {
    int fs;
    int xclk;
    int variant;
    int psram_dma;
    const char *name;
};
// 2026-12-10: under AI load the PSRAM-DMA mode garbled every config but default 16 MHz. Try the copy
// mode (DMA into internal SRAM, camera task copies; overflow is detected and the frame dropped).
const TuneCase TUNES[] = {
    {FRAMESIZE_QVGA, 16000000, CAM_DEFAULT, 1, "default 16MHz psramdma"},
    {FRAMESIZE_QVGA, 16000000, CAM_PROD, 0, "preset 16MHz copy"},
    {FRAMESIZE_QVGA, 20000000, CAM_PROD, 0, "preset 20MHz copy"},
    {FRAMESIZE_QVGA, 24000000, CAM_PROD, 0, "preset 26.7MHz copy"},
};
constexpr int TUNES_N = sizeof(TUNES) / sizeof(TUNES[0]);
constexpr uint32_t TUNE_MAGIC = 0x5A1E7E57u;
[[maybe_unused]] RTC_NOINIT_ATTR uint32_t s_tune_magic;
[[maybe_unused]] RTC_NOINIT_ATTR uint32_t s_tune_stage;

void small_luma(const camera_fb_t *fb, uint8_t *out80x60)
{
    for (int v = 0; v < 60; v++) {
        for (int u = 0; u < 80; u++) {
            out80x60[v * 80 + u] = (uint8_t)luma_at(fb->buf, fb->width, u * (int)fb->width / 80 + 1,
                                                    v * (int)fb->height / 60 + 1);
        }
    }
}

// Camera tuning under real load: every frame goes through the face tracker and the eye CNN, as in
// the full test, so PSRAM/DMA contention shows up. One config per boot.
[[maybe_unused]] void run_tune(FacePipe &pipe)
{
    const bool fresh = esp_reset_reason() != ESP_RST_SW || s_tune_magic != TUNE_MAGIC || s_tune_stage >= TUNES_N;
    if (fresh) {
        s_tune_magic = TUNE_MAGIC;
        s_tune_stage = 0;
        say(1, "DO CAMERA: ngoi truoc camera, nhin thang ong kinh, mo mat binh thuong (khoang 80 giay). Den LED sang = thay mat.");
        vTaskDelay(pdMS_TO_TICKS(10000));
    }
    led_init();
    const TuneCase &sc = TUNES[s_tune_stage];
    g_frame_size = sc.fs;
    g_xclk_hz = sc.xclk;
    g_psram_dma = sc.psram_dma;
    if (camera_start(sc.variant)) {
        vTaskDelay(pdMS_TO_TICKS(SPIKE_CAM_SETTLE_MS));
        pipe.reset();
        static uint8_t prev[80 * 60], cur[80 * 60];
        bool have_prev = false;
        unsigned frames = 0, bad_diff = 0, bad_rows = 0, bad_any = 0, kp = 0, eye_ok = 0, track = 0;
        double diff_sum = 0, d_sum = 0, d_sum2 = 0, glare = 0, ms_sum = 0;
        const int64_t t0 = now_us();
        int64_t last_full = 0;
        while (now_us() - t0 < (int64_t)SPIKE_TUNE_S * 1000000LL) {
            camera_fb_t *fb = esp_camera_fb_get();
            if (fb == NULL) {
                vTaskDelay(1);
                continue;
            }
            frames++;
            small_luma(fb, cur);
            int jumps = 0;
            int prev_row = -1;
            for (int v = 0; v < 60; v++) {
                int sum = 0;
                for (int u = 0; u < 80; u++) sum += cur[v * 80 + u];
                const int m = sum / 80;
                if (prev_row >= 0 && abs(m - prev_row) > SPIKE_TUNE_ROW_JUMP) jumps++;
                prev_row = m;
            }
            int d = 0;
            if (have_prev) {
                int acc = 0;
                for (int i = 0; i < 80 * 60; i++) acc += abs((int)cur[i] - (int)prev[i]);
                d = acc / (80 * 60);
                diff_sum += d;
            }
            const bool bd = have_prev && d > SPIKE_TUNE_DIFF;
            const bool br = jumps >= 3;
            bad_diff += bd;
            bad_rows += br;
            bad_any += bd || br;
            memcpy(prev, cur, sizeof(cur));
            have_prev = true;

            dl::image::img_t img = {};
            img.data = fb->buf;
            img.width = (uint16_t)fb->width;
            img.height = (uint16_t)fb->height;
            img.pix_type = PIX;
            const FaceObs o = pipe.step(img);
            const EyeObs e = eye_obs(fb, o);
            led_set(o.has_kp); // LED on = face seen: helps aim the camera during the sweep
            ms_sum += o.ms;
            track += o.mode == MODE_TRACK;
            if (o.has_kp) kp++;
            if (e.ok) {
                eye_ok++;
                d_sum += e.dist;
                d_sum2 += (double)e.dist * e.dist;
                glare += e.glare;
            }
            const int64_t now = now_us();
            if (now - last_full >= 2500000LL) {
                last_full = now;
                dump_full(fb, sc.name, o);
            }
            esp_camera_fb_return(fb);
            vTaskDelay(1);
        }
        const float secs = (now_us() - t0) / 1e6f;
        const double dm = eye_ok ? d_sum / eye_ok : 0.0;
        const double dsd = eye_ok > 1 ? sqrt(std::max(0.0, d_sum2 / eye_ok - dm * dm)) : 0.0;
        printf("SPIKE_TUNE cfg=\"%s\" frames=%u fps=%.1f bad_pct=%.1f bad_diff=%u bad_rows=%u mean_diff=%.1f "
               "kp_pct=%.1f track_pct=%.1f eye_ok_pct=%.1f eye_d=%.1f eye_d_sd=%.1f glare=%.3f ms=%.1f\n",
               sc.name, frames, frames / secs, frames ? 100.0f * bad_any / frames : 0.0f, bad_diff, bad_rows,
               frames > 1 ? diff_sum / (frames - 1) : 0.0, frames ? 100.0 * kp / frames : 0.0,
               frames ? 100.0 * track / frames : 0.0, frames ? 100.0 * eye_ok / frames : 0.0, dm, dsd,
               eye_ok ? glare / eye_ok : 0.0, frames ? ms_sum / frames : 0.0);
    } else {
        printf("SPIKE_TUNE cfg=\"%s\" camera_failed\n", sc.name);
    }
    s_tune_stage = s_tune_stage + 1;
    if (s_tune_stage < TUNES_N) {
        fflush(stdout);
        vTaskDelay(pdMS_TO_TICKS(100));
        esp_restart();
    }
    s_tune_magic = 0;
    say(3, "XONG do camera. Cam on!");
    printf("SPIKE_DONE\n");
}

void heap_line(const char *tag)
{
    printf("SPIKE_HEAP tag=%s internal_free=%u internal_largest=%u psram_free=%u\n", tag,
           (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
           (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
           (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}

} // namespace

extern "C" void app_main(void)
{
    printf("SPIKE_START built=%s %s idf=%s mode=%s reset=%d\n", __DATE__, __TIME__, esp_get_idf_version(),
           SPIKE_APP_MODE_DIAG ? "diag" : (SPIKE_APP_MODE_AIM ? "aim" : "test"), (int)esp_reset_reason());
    heap_line("boot");
    buzzer_init();
    int64_t t0 = now_us();
    FacePipe *pipe = new FacePipe();
    printf("SPIKE_LOAD ms=%.1f\n", (now_us() - t0) / 1000.0);
    // primary model drives the alarm; the other one only runs in the calibration and free run, logged
    if (g_cnn.init(SPIKE_CNN_PRIMARY)) g_cnn.self_test();
#if SPIKE_CNN_SHADOW
    if (g_cnn2.init(1 - SPIKE_CNN_PRIMARY)) g_cnn2.self_test();
#endif
    heap_line("models_loaded");

#if SPIKE_APP_MODE_DIAG == 4
    run_tune(*pipe);
    vTaskDelay(portMAX_DELAY);
#elif SPIKE_APP_MODE_DIAG == 3
    (void)pipe;
    run_snap();
    vTaskDelay(portMAX_DELAY);
#elif SPIKE_APP_MODE_DIAG == 2
    run_size_sweep(*pipe);
    vTaskDelay(portMAX_DELAY);
#elif SPIKE_APP_MODE_DIAG
    run_diag(*pipe);
    vTaskDelay(portMAX_DELAY);
#elif SPIKE_APP_MODE_AIM
    run_aim(*pipe);
#else
    const bool fresh = esp_reset_reason() != ESP_RST_SW || s_magic != RUN_MAGIC || s_stage > CAM_TEST_N;
    if (fresh) {
        s_magic = RUN_MAGIC;
        s_stage = 0;
        for (int i = SPIKE_COUNTDOWN_S; i > 0; i -= 2) {
            char msg[96];
            snprintf(msg, sizeof(msg), "Ngoi truoc camera, mat nhin thang ong kinh, MO mat. Bat dau sau %d giay.", i);
            say(i == SPIKE_COUNTDOWN_S ? 1 : 0, msg);
            vTaskDelay(pdMS_TO_TICKS(2000));
        }
        say(1, "PHA 1: so sanh 2 cau hinh camera (khoang 40 giay, board tu khoi dong lai giua cac lan). Ngoi yen, mo mat.");
    }

    // ---- phase 1: one camera variant per boot ----
    if (s_stage < CAM_TEST_N) {
        const CamCase &cc = CAM_TEST[s_stage];
        const int k = (int)s_stage;
        s_kp[k] = -1.0f;
        s_fps[k] = 0.0f;
        s_bad[k] = 100.0f;
        g_xclk_hz = cc.xclk;
        g_psram_dma = cc.psram_dma;
        printf("SPIKE_CAMCASE k=%d name=%s\n", k, cc.name);
        if (camera_start(cc.variant)) {
            const CamResult r = run_camera_variant(*pipe, cc.variant);
            s_kp[k] = r.frames ? 100.0f * r.kp / r.frames : 0.0f;
            s_fps[k] = r.frames / r.seconds;
            s_bad[k] = r.frames ? 100.0f * r.bad / r.frames : 100.0f;
        }
        s_stage = s_stage + 1;
        printf("SPIKE_RESTART next_stage=%u\n", (unsigned)s_stage);
        fflush(stdout);
        vTaskDelay(pdMS_TO_TICKS(100));
        esp_restart();
    }

    int best = -1;
    float best_kp = -1.0f, best_fps = 0.0f;
    for (int k = 0; k < CAM_TEST_N; k++) {
        printf("SPIKE_CAMSUM v=%s kp_pct=%.1f fps=%.1f bad_pct=%.1f\n", CAM_TEST[k].name, s_kp[k], s_fps[k], s_bad[k]);
        if (s_kp[k] < 0 || s_bad[k] > SPIKE_CAM_MAX_BAD_PCT) continue;
        if (s_kp[k] > best_kp + 2.0f || (fabsf(s_kp[k] - best_kp) <= 2.0f && s_fps[k] > best_fps)) {
            best = k;
            best_kp = s_kp[k];
            best_fps = s_fps[k];
        }
    }
    s_magic = 0; // next boot starts fresh
    if (best < 0) {
        printf("SPIKE_ERROR camera not available\nSPIKE_DONE\n");
        return;
    }
    printf("SPIKE_BEST camera=%s kp_pct=%.1f fps=%.1f\n", CAM_TEST[best].name, best_kp, best_fps);

    // ---- phase 2 and 3 on the best camera setup ----
    g_xclk_hz = CAM_TEST[best].xclk;
    g_psram_dma = CAM_TEST[best].psram_dma;
    if (!camera_start(CAM_TEST[best].variant)) {
        printf("SPIKE_ERROR camera restart failed\nSPIKE_DONE\n");
        return;
    }
    eye_model_t model;
    const bool calib_ok = run_calibration(*pipe, model);
    if (g_cnn.ok() && SPIKE_CNN_FIXED) {
        // the trained model needs no per-person calibration: fixed threshold on p(closed)
        model.ok = 1;
        model.feat = EYE_FEAT_CNN;
        model.thr = SPIKE_CNN_THR;
        model.hyst = SPIKE_CNN_HYST;
        model.closed_below = 0;
        printf("SPIKE_MODEL using=cnn thr=%.2f hyst=%.2f\n", model.thr, model.hyst);
    }
    if (calib_ok || g_cnn.ok()) {
        run_free(*pipe, model);
    } else {
        printf("SPIKE_NOTE calibration failed: not enough frames with both eyes, free run skipped\n");
    }
    heap_line("end");
    printf("SPIKE_STACK main_min_free_bytes=%u\n", (unsigned)uxTaskGetStackHighWaterMark(NULL));
    say(3, "XONG. Cam on!");
    printf("SPIKE_DONE\n");
    vTaskDelay(portMAX_DELAY);
#endif
}
