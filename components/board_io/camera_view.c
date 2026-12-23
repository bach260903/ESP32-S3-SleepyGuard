/* Feature 008, D-027: see camera_view.h. */
#include "sdkconfig.h"

#if CONFIG_BRINGUP_FACE_ZOOM

#include "camera_view.h"

#include <math.h>
#include <stdatomic.h>

#include "bringup_config.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "view_frame.h"

/* OV3660: 2048 x 1536 active pixels inside a border the driver reads as well (ratio_table 4x3: 0..2079,
 * 0..1547). The output size, the binning and the total size (frame rate) stay as they are; the sensor's own
 * scaler fits the window into 320 x 240. */
#define SENSOR_W 2048
#define SENSOR_H 1536
#define SENSOR_BORDER_X 31
#define SENSOR_BORDER_Y 11
#define REG_X_START 0x3800
#define REG_Y_START 0x3802
#define REG_X_END 0x3804
#define REG_Y_END 0x3806
#define SENSOR_PER_PX ((float)SENSOR_W / (float)BRINGUP_FRAME_WIDTH)

static const char *TAG = "view";

static const view_config_t CFG = {
    (float)BRINGUP_FRAME_WIDTH, (float)BRINGUP_FRAME_HEIGHT, VIEW_ZOOM, VIEW_MAX_EYE_DIST, VIEW_BELOW_EYES,
    VIEW_EDGE_SIDE, VIEW_EDGE_UP, VIEW_EDGE_DOWN, VIEW_STEADY, VIEW_SETTLE_MS, VIEW_EDGE_MS, VIEW_LOST_MS,
    VIEW_REST_MS, VIEW_GAP_MS, VIEW_JUDGE_MS, VIEW_HOME_DIST, VIEW_RECHECK_MS,
};

static view_state_t s_state;
/* the driver's place from the supervisor task, packed: bit 31 known, 9 bits x, 8 bits y, 8 bits 2 x d */
static atomic_uint s_home;
static atomic_bool s_hold;    /* camera_view_hold_wide */
static bool s_on;             /* zoom usable: valid settings and the sensor takes the windows */
static bool s_failed;         /* the sensor holds an unknown window */
static unsigned s_epoch;
static bool s_settling;
static uint64_t s_set_us;     /* the last window was written at */
static bool s_fresh_dropped;  /* the first picture after it has been dropped */
static int s_x_end = SENSOR_W + SENSOR_BORDER_X, s_y_end = SENSOR_H + SENSOR_BORDER_Y;

/* one axis: never let the start pass the end, also not between two writes */
static int set_axis(sensor_t *sensor, int reg_start, int reg_end, int start, int end, int *cur_end)
{
    int rc;
    if (end >= *cur_end) {
        rc = sensor->set_reg(sensor, reg_end, 0xffff, end) || sensor->set_reg(sensor, reg_start, 0xffff, start);
    } else {
        rc = sensor->set_reg(sensor, reg_start, 0xffff, start) || sensor->set_reg(sensor, reg_end, 0xffff, end);
    }
    *cur_end = end;
    return rc;
}

/* writes the window for *v and puts what the sensor really shows (rounded to its grid) back into *v */
static bool set_window(sensor_t *sensor, view_t *v)
{
    const int w = (int)lroundf((float)SENSOR_W / v->zoom) & ~15;
    const int h = w * 3 / 4;
    int x = (int)lroundf(v->x0 * SENSOR_PER_PX) & ~7, y = (int)lroundf(v->y0 * SENSOR_PER_PX) & ~7;
    x = x < 0 ? 0 : (x > SENSOR_W - w ? SENSOR_W - w : x);
    y = y < 0 ? 0 : (y > SENSOR_H - h ? SENSOR_H - h : y);
    const int rc = set_axis(sensor, REG_X_START, REG_X_END, x, x + w + SENSOR_BORDER_X, &s_x_end) ||
                   set_axis(sensor, REG_Y_START, REG_Y_END, y, y + h + SENSOR_BORDER_Y, &s_y_end);
    v->x0 = (float)x / SENSOR_PER_PX;
    v->y0 = (float)y / SENSOR_PER_PX;
    v->zoom = (float)SENSOR_W / (float)w;
    s_set_us = (uint64_t)esp_timer_get_time();
    s_settling = true;
    s_fresh_dropped = false;
    s_epoch++;
    return rc == 0;
}

static void apply(sensor_t *sensor, view_t v, const char *reason, uint64_t at_ms)
{
    const bool ok = set_window(sensor, &v);
    s_state.view = v;
    ESP_LOGI(TAG, "VIEW_SET reason=%s zoom=%.2f x0=%.1f y0=%.1f n=%u result=%s at_ms=%llu", reason, (double)v.zoom,
             (double)v.x0, (double)v.y0, (unsigned)s_state.moves, ok ? "ok" : "sensor_error", (unsigned long long)at_ms);
    if (ok) return;
    /* back to the whole field for good; if even that fails the worker reports the pictures as invalid and the
     * supervisor restarts the camera, which loads the whole field again */
    s_on = false;
    view_t wide = {0.0f, 0.0f, 1.0f};
    s_failed = !set_window(sensor, &wide);
    s_state.view = wide;
    ESP_LOGE(TAG, "VIEW_OFF reason=sensor_error whole_field=%s", s_failed ? "failed" : "ok");
}

void camera_view_start(sensor_t *sensor, uint64_t now_ms)
{
    (void)sensor; /* esp_camera_init has just loaded the whole field */
    view_init(&s_state, &CFG, now_ms);
    s_on = view_config_valid(&CFG);
    s_failed = false;
    s_settling = false;
    s_epoch++;
    s_x_end = SENSOR_W + SENSOR_BORDER_X;
    s_y_end = SENSOR_H + SENSOR_BORDER_Y;
    ESP_LOGI(TAG, "VIEW_READY zoom=%.2f result=%s", (double)VIEW_ZOOM, s_on ? "ok" : "invalid_config");
}

static unsigned clamp_bits(float v, unsigned max)
{
    const long i = lroundf(v);
    return i < 0 ? 0U : (i > (long)max ? max : (unsigned)i);
}

void camera_view_set_home(bool known, float cx, float cy, float d)
{
    atomic_store(&s_home, known ? 0x80000000U | (clamp_bits(cx, 511U) << 16) | (clamp_bits(cy, 255U) << 8) |
                                      clamp_bits(2.0f * d, 255U)
                                : 0U);
}

void camera_view_hold_wide(bool hold)
{
    atomic_store(&s_hold, hold);
}

bool camera_view_ok(void)
{
    return !s_failed;
}

bool camera_view_drop(const camera_fb_t *frame)
{
    if (!s_settling) return false;
    const uint64_t began_us = (uint64_t)frame->timestamp.tv_sec * 1000000ULL + (uint64_t)frame->timestamp.tv_usec;
    if (began_us <= s_set_us) return true;
    if (!s_fresh_dropped) {
        s_fresh_dropped = true; /* its rows were exposed while the window changed */
        return true;
    }
    s_settling = false;
    return false;
}

unsigned camera_view_epoch(void)
{
    return s_epoch;
}

void camera_view_analysed(sensor_t *sensor, bringup_frame_analysis_t *a, uint64_t at_ms)
{
    const view_t v = s_state.view; /* of this picture */
    a->zoom = v.zoom;
    if (a->broken) return;
    /* the longer of eye distance and eye-to-mouth distance: a turned head is not a small one */
    const float em = a->face ? a->mouth / cosf(a->roll_deg * 0.017453293f) / FACE_EYE_MOUTH_RATIO : 1.0f;
    const float size = a->eye_dist_px * (em > 1.0f ? em : 1.0f);
    const float cx = a->eye_cx, cy = a->eye_cy;
    if (a->face) {
        a->eye_cx = view_wide_x(&v, cx);
        a->eye_cy = view_wide_y(&v, cy);
        a->eye_dist_px = view_wide_len(&v, a->eye_dist_px);
    }
    if (!s_on) return;
    const unsigned h = atomic_load(&s_home);
    view_set_home(&s_state, (h >> 31) != 0U, (float)((h >> 16) & 511U), (float)((h >> 8) & 255U), 0.5f * (float)(h & 255U));
    view_hold_wide(&s_state, atomic_load(&s_hold));
    const view_step_t st = view_update(&s_state, a->face, cx, cy, size, at_ms);
    if (!st.settled) {
        a->eye_ok = false; /* a moment later the same eyes are read with more pixels: no mix of both */
        a->p_yawn = -1.0f;
    }
    if (st.set) apply(sensor, st.view, st.reason, at_ms);
}

#if CONFIG_BRINGUP_VIEW_BENCH
/* ---------------------------------------------------------------- bench: is the window where we think it is?
 * A grey 80 x 60 copy of the whole picture is compared with the picture of a window, shrunk to the same
 * scale. direct: at the place the window should show; mirror_x, flip_y, both: if the sensor counted its columns
 * or rows from the other side; same: if the window had no effect. 1 = the same picture. */
#define TW 80
#define TH 60

static float *s_wide_thumb, *s_near_thumb;

static float luma(const uint8_t *p)
{
    const unsigned px = ((unsigned)p[0] << 8) | p[1];
    return 0.299f * (float)((px >> 11) << 3) + 0.587f * (float)(((px >> 5) & 63U) << 2) + 0.114f * (float)((px & 31U) << 3);
}

/* mean grey of cell (u, v) of a w x h grid over the picture */
static void shrink(const uint8_t *rgb565, int w, int h, float *out)
{
    for (int v = 0; v < h; v++) {
        const int y0 = v * 240 / h, y1 = (v + 1) * 240 / h;
        for (int u = 0; u < w; u++) {
            const int x0 = u * 320 / w, x1 = (u + 1) * 320 / w;
            float sum = 0.0f;
            for (int y = y0; y < y1; y++) {
                for (int x = x0; x < x1; x++) sum += luma(rgb565 + (y * 320 + x) * 2);
            }
            out[v * w + u] = sum / (float)((y1 - y0) * (x1 - x0));
        }
    }
}

/* correlation of the w x h grid b with the whole-field grid a at (ox, oy); -2 outside */
static float ncc(const float *a, const float *b, int w, int h, int ox, int oy)
{
    if (ox < 0 || oy < 0 || ox + w > TW || oy + h > TH) return -2.0f;
    float sa = 0, sb = 0, saa = 0, sbb = 0, sab = 0;
    for (int v = 0; v < h; v++) {
        for (int u = 0; u < w; u++) {
            const float p = a[(v + oy) * TW + u + ox], q = b[v * w + u];
            sa += p;
            sb += q;
            saa += p * p;
            sbb += q * q;
            sab += p * q;
        }
    }
    const float n = (float)(w * h), va = saa - sa * sa / n, vb = sbb - sb * sb / n;
    return va > 1.0f && vb > 1.0f ? (sab - sa * sb / n) / sqrtf(va * vb) : 0.0f;
}

static float best_ncc(int w, int h, float ex, float ey, int *dx, int *dy)
{
    const int cx = (int)lroundf(ex), cy = (int)lroundf(ey);
    float best = -2.0f;
    for (int j = -4; j <= 4; j++) {
        for (int i = -4; i <= 4; i++) {
            const float c = ncc(s_wide_thumb, s_near_thumb, w, h, cx + i, cy + j);
            if (c > best) {
                best = c;
                if (dx) *dx = i;
                if (dy) *dy = j;
            }
        }
    }
    return best;
}

bool camera_view_bench(sensor_t *sensor, const camera_fb_t *frame, bool broken)
{
    /* the usual place of a driver, then towards the corners: no window equals its own mirror image */
    static const float at[][2] = {{66, 34}, {8, 6}, {112, 8}, {6, 84}, {110, 82}, {66, 34}, {30, 60}, {90, 20}};
    static unsigned i, waited, n_wide, n_near, bad_wide, bad_near;
    static bool wide = true, done;
    static uint64_t set_ms;
    if (done) return false;
    if (s_wide_thumb == NULL) {
        s_wide_thumb = heap_caps_malloc(TW * TH * sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        s_near_thumb = heap_caps_malloc(TW * TH * sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (s_wide_thumb == NULL || s_near_thumb == NULL) {
            done = true;
            return false;
        }
    }
    n_wide += wide;
    n_near += !wide;
    bad_wide += wide && broken;
    bad_near += !wide && broken;
    if (waited == 0U && set_ms != 0U) {
        ESP_LOGI(TAG, "VIEW_CHECK gap_ms=%llu (window set to first analysed picture)",
                 (unsigned long long)((uint64_t)esp_timer_get_time() / 1000U - set_ms));
    }
    if (++waited < (i == 0U && wide ? 30U : 12U)) return true; /* let the exposure settle */
    waited = 0U;
    view_t v = {0.0f, 0.0f, 1.0f};
    if (wide) {
        shrink(frame->buf, TW, TH, s_wide_thumb);
        v = (view_t){at[i][0], at[i][1], VIEW_ZOOM};
    } else {
        const view_t n = s_state.view;
        const int w = (int)lroundf(TW / n.zoom), h = (int)lroundf(TH / n.zoom);
        const float cell = 320.0f / TW, ex = n.x0 / cell, ey = n.y0 / cell;
        float mean = 0, var = 0;
        for (int k = 0; k < TW * TH; k++) mean += s_wide_thumb[k] / (TW * TH);
        for (int k = 0; k < TW * TH; k++) var += (s_wide_thumb[k] - mean) * (s_wide_thumb[k] - mean) / (TW * TH);
        shrink(frame->buf, w, h, s_near_thumb);
        int dx = 0, dy = 0;
        const float direct = best_ncc(w, h, ex, ey, &dx, &dy);
        const float mx = best_ncc(w, h, (float)(TW - w) - ex, ey, NULL, NULL);
        const float fy = best_ncc(w, h, ex, (float)(TH - h) - ey, NULL, NULL);
        const float both = best_ncc(w, h, (float)(TW - w) - ex, (float)(TH - h) - ey, NULL, NULL);
        shrink(frame->buf, TW, TH, s_near_thumb);
        const float same = ncc(s_wide_thumb, s_near_thumb, TW, TH, 0, 0);
        ESP_LOGI(TAG, "VIEW_CHECK i=%u x0=%.1f y0=%.1f zoom=%.2f grey_mean=%.1f grey_std=%.1f direct=%.3f dx=%d dy=%d "
                      "mirror_x=%.3f flip_y=%.3f both=%.3f same=%.3f",
                 i, (double)n.x0, (double)n.y0, (double)n.zoom, (double)mean, (double)sqrtf(var), (double)direct, dx, dy,
                 (double)mx, (double)fy, (double)both, (double)same);
        i++;
    }
    const bool ok = set_window(sensor, &v);
    s_state.view = v;
    set_ms = (uint64_t)esp_timer_get_time() / 1000U;
    if (!ok) ESP_LOGE(TAG, "VIEW_CHECK sensor_error");
    wide = !wide;
    if (i == sizeof(at) / sizeof(at[0])) {
        done = true;
        heap_caps_free(s_wide_thumb);
        heap_caps_free(s_near_thumb);
        view_init(&s_state, &CFG, set_ms); /* the whole field has just been set again */
        ESP_LOGI(TAG, "VIEW_CHECK done wide_frames=%u wide_broken=%u near_frames=%u near_broken=%u", n_wide, bad_wide,
                 n_near, bad_near);
    }
    return true;
}
#endif

#endif /* CONFIG_BRINGUP_FACE_ZOOM */
