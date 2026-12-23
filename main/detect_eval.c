/* Feature 004 US3 (T010, T017): labelled bench run. The board first runs the guided calibration
 * (D-019: 1 long beep = eyes open, 2 beeps = eyes closed, 3 beeps = done), then
 * plays its own cue schedule (1 beep = open the eyes, 2 beeps = close them, 3 beeps = read the screen, or the end) and logs
 * one EVAL_FRAME line of numbers per analysed frame with the current label (K during the calibration),
 * for tools/check_detect_log.py. The alert service does not run; after the calibration the same eye
 * decision (with the D-020 posture gate) and alert logic as the normal firmware run silently on the same
 * frames and log EVAL_EYE / EVAL_ALERT lines, so a run shows where the normal firmware would alarm.
 * No image data is kept or sent (D-009), except in the D-024 training capture schedule, which sends
 * labelled 48x48 eye and mouth crops as EVAL_CROP text lines. Enabled only by CONFIG_BRINGUP_DETECT_EVAL. */
#include "sdkconfig.h"

#if CONFIG_BRINGUP_DETECT_EVAL

#include <stdatomic.h>
#include <stdint.h>

#include "alert_logic.h"
#include "alert_output.h"
#include "bringup_camera.h"
#include "bringup_config.h"
#include "detect_service.h"
#include "yawn_detect.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "eye_calib.h"
#include "eye_decision.h"
#include "face_eye.h"
#include "posture_gate.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

static const char *TAG = "eval";

typedef struct {
    char label;       /* O open, C closed, B between (ignored) */
    uint32_t ms;      /* segment length */
    uint8_t beeps;
    const char *text; /* ASCII, also shown in the log */
} cue_t;

#if CONFIG_BRINGUP_DETECT_EVAL_POSTURE
/* posture run (D-020): each step starts with 1 beep, the person follows a numbered list. Labels: O open
 * at the camera, C eyes closed sitting upright, H phone held at the chest, L phone in the lap leaning over
 * it, N simulated sleep (back against the seat, head drops, eyes closed), F lean forward towards the camera
 * with open eyes, R lean back with open eyes, P a long look at the phone (must end in ALARM: the posture
 * gate holds closed-looking eyes back for EYE_AWAY_HOLD_MS only). About 95 s. */
static const cue_t CUES[] = {
    {'B', 3000, 0, "Hieu chinh xong, chuan bi buoc 1"},
    {'O', 6000, 1, "1 Nhin camera, mat mo"},
    {'C', 5000, 1, "2 Ngoi thang, nham mat"},
    {'O', 6000, 1, "3 Nhin camera, mat mo"},
    {'H', 6000, 1, "4 Cam dien thoai truoc nguc, liec xem"},
    {'O', 6000, 1, "5 Nhin camera, mat mo"},
    {'L', 6000, 1, "6 Dien thoai tren dui, cui nguoi liec xem"},
    {'O', 6000, 1, "7 Nhin camera, mat mo"},
    {'N', 6000, 1, "8 Gia ngu gat: lung tua ghe, dau guc xuong, nham mat"},
    {'O', 6000, 1, "9 Nhin camera, mat mo"},
    {'F', 6000, 1, "10 Chom nguoi toi gan camera, mat mo"},
    {'O', 6000, 1, "11 Nhin camera, mat mo"},
    {'R', 6000, 1, "12 Nga nguoi ra sau, mat mo, nhin camera"},
    {'O', 6000, 1, "13 Nhin camera, mat mo"},
    {'P', 12000, 1, "14 Cam dien thoai truoc nguc, nhin lien tuc toi buoc sau"},
    {'O', 5000, 1, "15 Nhin camera, mat mo"},
};
#define EVAL_SETTLE_MS 1500U /* moving into a posture takes longer than opening or closing the eyes */
#elif CONFIG_BRINGUP_DETECT_EVAL_YAWN
/* yawn run (feature 006): O mouth closed looking at the camera, Y a big yawn (real or acted), T talking
 * (count aloud), S smile or laugh. Talking and laughing must not count as yawns. About 100 s. */
static const cue_t CUES[] = {
    {'B', 3000, 0, "Hieu chinh xong, chuan bi buoc 1"},
    {'O', 6000, 1, "1 Nhin camera, ngam mieng"},
    {'Y', 8000, 1, "2 Ngap mot cai that to"},
    {'O', 6000, 1, "3 Nhin camera, ngam mieng"},
    {'T', 8000, 1, "4 Dem to tu 1 den 10"},
    {'O', 6000, 1, "5 Nhin camera, ngam mieng"},
    {'Y', 8000, 1, "6 Ngap mot cai that to"},
    {'O', 6000, 1, "7 Nhin camera, ngam mieng"},
    {'S', 6000, 1, "8 Cuoi tuoi, cuoi thanh tieng"},
    {'O', 6000, 1, "9 Nhin camera, ngam mieng"},
    {'Y', 8000, 1, "10 Ngap mot cai that to"},
    {'O', 6000, 1, "11 Nhin camera, ngam mieng"},
    {'T', 8000, 1, "12 Doc to ten 5 mon an"},
    {'O', 6000, 1, "13 Nhin camera, ngam mieng"},
};
#define EVAL_SETTLE_MS 1500U
#elif CONFIG_BRINGUP_DETECT_EVAL_CAPTURE || CONFIG_BRINGUP_DETECT_EVAL_POSES
#if CONFIG_BRINGUP_FACE_ZOOM && CONFIG_BRINGUP_DETECT_EVAL_POSES
/* POSES with the face zoom: one half of every step in the whole field, the other half enlarged, so that both are
 * measured on the same person, in the same pose and light (EVAL_FRAME z=, tools/compare_eye_models.py) */
#define EVAL_BOTH_VIEWS 1
#define POSE_MS 5000
#else
#define POSE_MS 4000
#endif
/* Eyes open (O) and closed (C) in several head poses, then the open eyes that are easily read as closed: talking
 * (T), smiling (S), glancing down and squinting. CAPTURE (D-024) also sends the training crops; POSES (feature
 * 008) sends numbers only and is shorter: to compare two builds on the same person, one run after the other.
 *
 * Third version (2026-12-23). Before, every step had its own text: the person looked at the screen first and closed
 * the eyes about 3 s late, so many "closed" pictures showed open eyes. Now the screen is read only in the B steps
 * (3 beeps: read, take the pose, look at the camera); during a measurement there is nothing to read: 2 beeps =
 * close the eyes, 1 beep = open them and look at the camera. */
#define POSE_BLOCK(name) \
    {'C', POSE_MS, 2, name ": nham 1"}, {'O', POSE_MS, 1, name ": mo 1"}, \
    {'C', POSE_MS, 2, name ": nham 2"}, {'O', POSE_MS, 1, name ": mo 2"}
static const cue_t CUES[] = {
    {'B', 6000, 0, "Hieu chinh xong. Tu day CHI NGHE BIP, khong can doc: 2 bip = NHAM HAN mat, 1 bip = MO mat, nhin camera"},
    POSE_BLOCK("Thang"),
    {'B', 7000, 3, "DOC: quay dau nhe sang TRAI, giu nguyen, roi nhin camera va nghe bip"},
    POSE_BLOCK("Trai"),
    {'B', 7000, 3, "DOC: quay dau nhe sang PHAI, giu nguyen, roi nhin camera va nghe bip"},
    POSE_BLOCK("Phai"),
    {'B', 7000, 3, "DOC: CUI dau nhe, giu nguyen, roi nhin camera va nghe bip"},
    POSE_BLOCK("Cui"),
#if CONFIG_BRINGUP_DETECT_EVAL_CAPTURE
    {'B', 7000, 3, "DOC: NGUA dau nhe, giu nguyen, roi nhin camera va nghe bip"},
    POSE_BLOCK("Ngua"),
    {'B', 6000, 3, "DOC: nhin thang. Nghe 1 bip thi NHEO mat nhu bi nang choi, khong nham han"},
    {'O', 5000, 1, "Nheo mat"},
#endif
    {'B', 6000, 3, "DOC: nhin thang. Nghe 1 bip thi DEM TO tu 1 den 10"},
    {'T', 8000, 1, "Dem to"},
    {'B', 6000, 3, "DOC: nghe 1 bip thi CUOI tuoi, mat van mo"},
    {'S', 5000, 1, "Cuoi"},
    {'B', 6000, 3, "DOC: nghe 1 bip thi LIEC mat xuong duoi, dau giu yen"},
    {'O', 5000, 1, "Liec mat xuong duoi"},
    {'B', 5000, 3, "DOC: nhin thang camera, mat mo binh thuong. Sap xong"},
    {'O', 5000, 1, "Thang: mo cuoi"},
};
#define EVAL_SETTLE_MS 1500U
#else
/* after the calibration: 3 s pause, then 6 x (8 s open, 5 s closed), then 6 s open: about 87 s */
static const cue_t CUES[] = {
    {'B', 3000, 0, "Hieu chinh xong. Sap bat dau: 1 bip = MO mat, 2 bip = NHAM mat"},
    {'O', 8000, 1, "MO mat"}, {'C', 5000, 2, "NHAM mat"},
    {'O', 8000, 1, "MO mat"}, {'C', 5000, 2, "NHAM mat"},
    {'O', 8000, 1, "MO mat"}, {'C', 5000, 2, "NHAM mat"},
    {'O', 8000, 1, "MO mat"}, {'C', 5000, 2, "NHAM mat"},
    {'O', 8000, 1, "MO mat"}, {'C', 5000, 2, "NHAM mat"},
    {'O', 8000, 1, "MO mat"}, {'C', 5000, 2, "NHAM mat"},
    {'O', 6000, 1, "MO mat"},
};
#define EVAL_SETTLE_MS 1000U /* frames this soon after a cue are labelled B (reaction time) */
#endif

/* silent copy of the normal decision path (eval task only) */
static eye_decision_t s_dec;
static eye_auto_t s_auto;         /* D-034 */
static alert_state_t s_alert;
static drowsy_monitor_t s_drowsy; /* D-021 */
static yawn_detect_t s_yawn;      /* feature 006 */
static posture_model_t s_posture; /* D-020 / D-028 */
static int s_drowsy_level;

static atomic_char s_label = 'K'; /* K: calibration, not scored */
static atomic_uint s_cue_ms; /* ms since boot, 32 bits are enough for a bench run */
static atomic_bool s_done;

static uint64_t now_ms(void)
{
    return (uint64_t)(esp_timer_get_time() / 1000);
}

/* label of a moment: the current step, B within EVAL_SETTLE_MS of its cue (or before it) */
static char label_at(uint64_t at_ms)
{
    const char lab = atomic_load(&s_label);
    if (lab != 'K' && at_ms < (uint64_t)atomic_load(&s_cue_ms) + EVAL_SETTLE_MS) {
        return 'B';
    }
    return lab;
}

#if CONFIG_BRINGUP_DETECT_EVAL_CAPTURE
/* D-024: one EVAL_CROP line per crop, base64 of FACE_CAP_N x FACE_CAP_N grey bytes (row major) */
static void crop_line(const face_eye_capture_t *c, char lab, char part, const uint8_t *px)
{
    static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    static char out[(FACE_CAP_N * FACE_CAP_N + 2) / 3 * 4 + 1];
    const size_t n = FACE_CAP_N * FACE_CAP_N;
    size_t o = 0;
    for (size_t i = 0; i < n; i += 3) {
        const uint32_t v = ((uint32_t)px[i] << 16) | ((i + 1 < n ? (uint32_t)px[i + 1] : 0U) << 8) |
                           (i + 2 < n ? (uint32_t)px[i + 2] : 0U);
        out[o++] = B64[(v >> 18) & 63U];
        out[o++] = B64[(v >> 12) & 63U];
        out[o++] = i + 1 < n ? B64[(v >> 6) & 63U] : '=';
        out[o++] = i + 2 < n ? B64[v & 63U] : '=';
    }
    out[o] = '\0';
    ESP_LOGI(TAG, "EVAL_CROP t=%llu lab=%c part=%c n=%d d=%.1f b64=%s", (unsigned long long)c->at_ms, lab, part,
             FACE_CAP_N, (double)c->eye_dist_px, out);
}

static unsigned s_crops_sent;

static void capture_step(uint64_t now)
{
    static uint64_t last_req;
    const face_eye_capture_t *c = face_eye_capture_ready();
    if (c != NULL) {
        const char lab = label_at(c->at_ms);
        if (lab != 'B' && lab != 'K') {
            if (c->eyes) {
                crop_line(c, lab, 'L', c->left);
                crop_line(c, lab, 'R', c->right);
            }
            if (c->mouth) {
                crop_line(c, lab, 'M', c->mouth_px);
            }
            s_crops_sent++;
        }
        face_eye_capture_release();
    }
    if (now - last_req >= CROP_CAPTURE_EVERY_MS) {
        face_eye_capture_request();
        last_req = now;
    }
}
#endif

static void beeps(unsigned n)
{
    for (unsigned i = 0; i < n; i++) {
        alert_output_set(true, true);
        vTaskDelay(pdMS_TO_TICKS(150));
        alert_output_set(false, false);
        vTaskDelay(pdMS_TO_TICKS(200));
    }
}

/* plays one D-019 calibration cue without blocking the frame loop */
static void cue_play_task(void *arg)
{
    const alert_cue_t cue = (alert_cue_t)(uintptr_t)arg;
    const uint64_t t0 = now_ms();
    bool on = false;
    uint32_t edge = 0;
    while (alert_cue_level(cue, now_ms() - t0, &on, &edge)) {
        alert_output_set(on, on);
        const TickType_t ticks = pdMS_TO_TICKS(edge ? edge : 1U);
        vTaskDelay(ticks ? ticks : 1);
    }
    alert_output_set(false, false);
    vTaskDelete(NULL);
}

static void play_cue(alert_cue_t cue)
{
    xTaskCreate(cue_play_task, "eval_cb", 2048, (void *)(uintptr_t)cue, 4, NULL);
}

static void wait_until(uint64_t t)
{
    const uint64_t now = now_ms();
    if (now < t) vTaskDelay(pdMS_TO_TICKS(t - now));
}

static void cue_task(void *arg)
{
    (void)arg;
#if EVAL_BOTH_VIEWS
    unsigned measured = 0;
#endif
    for (size_t i = 0; i < sizeof(CUES) / sizeof(CUES[0]); i++) {
        const cue_t *c = &CUES[i];
        atomic_store(&s_cue_ms, (unsigned)now_ms());
        atomic_store(&s_label, c->label);
        ESP_LOGI(TAG, "EVAL_CUE label=%c t=%llu beeps=%u text=\"%s\"", c->label, (unsigned long long)now_ms(),
                 (unsigned)c->beeps, c->text);
        const uint64_t start = now_ms();
#if EVAL_BOTH_VIEWS
        /* whole first, enlarged first, enlarged first, whole first, ...: both orders for open and for closed eyes */
        const bool whole_first = ((measured + 1U) / 2U) % 2U == 0U;
        if (c->label != 'B') bringup_camera_hold_wide(whole_first);
#endif
        beeps(c->beeps);
#if EVAL_BOTH_VIEWS
        if (c->label != 'B') {
            wait_until(start + EVAL_SETTLE_MS + (c->ms - EVAL_SETTLE_MS) / 2U);
            bringup_camera_hold_wide(!whole_first);
            measured++;
        }
#endif
        wait_until(start + c->ms);
    }
    atomic_store(&s_label, 'B');
    beeps(3);
    atomic_store(&s_done, true);
    vTaskDelete(NULL);
}

static bool calib_step(eye_calib_t *calib, const bringup_frame_analysis_t *a, uint64_t at_ms)
{
    if (a->face && !a->broken) {
        const posture_t pose = detect_service_posture_of(a);
        eye_calib_posture(calib, &pose, at_ms); /* D-020 baseline from the open phase */
    }
    const eye_calib_event_t ev = eye_calib_frame(calib, a->eye_ok && !a->broken, a->p_closed, at_ms);
    switch (ev) {
    case CALIB_EV_CUE_OPEN: play_cue(ALERT_CUE_OPEN); break;
    case CALIB_EV_CUE_CLOSE: play_cue(ALERT_CUE_CLOSE); break;
    case CALIB_EV_CUE_DONE: play_cue(ALERT_CUE_DONE); break;
    case CALIB_EV_CUE_FAIL:
    case CALIB_EV_DEFAULT: play_cue(ALERT_CUE_FAIL); break;
    default: break;
    }
    if (ev == CALIB_EV_CUE_OPEN || ev == CALIB_EV_CUE_CLOSE) {
        ESP_LOGI(TAG, "CALIB_EVENT ev=%s attempt=%u at_ms=%llu", eye_calib_event_name(ev), (unsigned)calib->attempt + 1U,
                 (unsigned long long)at_ms);
    } else if (ev == CALIB_EV_CUE_FAIL) {
        ESP_LOGW(TAG, "CALIB_FAIL reason=%s med_open=%.3f med_closed=%.3f n_open=%u n_closed=%u attempt=%u at_ms=%llu",
                 calib->fail_reason, (double)calib->median_open, (double)calib->median_closed,
                 (unsigned)calib->n_open, (unsigned)calib->n_closed, (unsigned)calib->attempt,
                 (unsigned long long)at_ms);
    } else if (ev == CALIB_EV_CUE_DONE || ev == CALIB_EV_DEFAULT) {
        ESP_LOGI(TAG, "CALIB_DONE thr=%.3f hyst=%.3f med_open=%.3f med_closed=%.3f n_open=%u n_closed=%u attempts=%u default=%d fallback=%d open_p90=%.3f at_ms=%llu",
                 (double)calib->threshold, (double)calib->hyst, (double)calib->median_open, (double)calib->median_closed,
                 (unsigned)calib->n_open, (unsigned)calib->n_closed, (unsigned)calib->attempt,
                 calib->used_default ? 1 : 0, calib->used_fallback ? 1 : 0, (double)calib->best_open_p90,
                 (unsigned long long)at_ms);
    }
    return ev == CALIB_EV_MONITOR;
}

static void shadow_start(const eye_calib_t *c, uint64_t at_ms)
{
    eye_decision_init(&s_dec, detect_service_eye_config(), at_ms);
    eye_auto_init(&s_auto, detect_service_auto_config(), at_ms);
    if (!c->used_default) {
        eye_auto_measured(&s_auto, c->median_open, c->median_closed, c->posture.valid, at_ms); /* as in detect_service.c */
    }
    /* as in detect_service.c: the levels of the calibration, or its fallback where nothing is in doubt */
    if (!eye_decision_set_levels(&s_dec, c->threshold, c->hyst, c->used_default ? c->threshold : s_auto.sure)) {
        ESP_LOGE(TAG, "EVAL_SHADOW threshold refused thr=%.3f", (double)c->threshold);
    }
    posture_model_init(&s_posture, &c->posture);
    const alert_config_t cfg = {ALERT_SUSPECT_MS, ALERT_ALARM_MS, ALERT_FAULT_REPEAT_MS, ALERT_TICK_MS,
                                ALERT_ALARM_MAX_MS, ALERT_FACE_LOST_ALARM_MS};
    alert_init(&s_alert, &cfg, at_ms);
    drowsy_init(&s_drowsy, detect_service_drowsy_config(), at_ms);
    const yawn_config_t ycfg = {YAWN_ON_THR, YAWN_OFF_THR, YAWN_MIN_MS, YAWN_MAX_MS, YAWN_GAP_MS,
                                YAWN_MEAN_THR, YAWN_BUSY_MAX, YAWN_BUSY_MS};
    yawn_init(&s_yawn, &ycfg);
    s_drowsy_level = 0;
}

static void shadow_log(const alert_transition_t *t, uint64_t at_ms)
{
    if (t->changed) {
        /* since: start of the closure that the alert logic is timing (0 when none) */
        ESP_LOGI(TAG, "EVAL_ALERT from=%s to=%s reason=%s since=%llu t=%llu", alert_phase_name(t->from),
                 alert_phase_name(t->to), t->reason ? t->reason : "-",
                 (unsigned long long)(s_alert.closed ? s_alert.closed_since_ms : 0U), (unsigned long long)at_ms);
    }
}

static void shadow_frame(const bringup_frame_analysis_t *a, const posture_frame_t *pf, uint64_t at_ms)
{
    if (a->face && a->eye_ok && !a->broken && pf->use_eyes) { /* D-034: the threshold follows the driver */
        const posture_t pose = detect_service_posture_of(a);
        (void)eye_auto_frame(&s_auto, &pose, a->p_closed, s_dec.eye == EYE_STATE_CLOSED, at_ms);
        (void)eye_decision_adjust(&s_dec, s_auto.thr, s_auto.hyst, s_auto.sure);
    }
    const eye_frame_t f = {a->broken, a->face && pf->face, a->eye_ok && pf->use_eyes, a->p_closed,
                           pf->cls == POSTURE_AWAY};
    const uint32_t cancels_before = s_dec.cancels;
    const uint32_t expiries_before = s_dec.away_hold_expiries;
    const eye_out_t out = eye_decision_frame(&s_dec, &f, at_ms);
    if (out != EYE_OUT_NONE) {
        ESP_LOGI(TAG, "EVAL_EYE obs=%s cancel=%d expired=%d t=%llu", eye_out_name(out),
                 s_dec.cancels != cancels_before ? 1 : 0, s_dec.away_hold_expiries != expiries_before ? 1 : 0,
                 (unsigned long long)at_ms);
        alert_observation_t obs = {ALERT_OBS_OPEN, at_ms, ALERT_SRC_CAMERA, NULL, NULL};
        switch (out) {
        case EYE_OUT_CLOSED: obs.kind = ALERT_OBS_CLOSED; break;
        case EYE_OUT_NO_FACE: obs.kind = ALERT_OBS_NO_FACE; break;
        case EYE_OUT_FAULT_GARBLED:
            obs.kind = ALERT_OBS_CAMERA_FAULT;
            obs.fault_code = "FRAME_GARBLED";
            obs.cause = "garbled_frames";
            break;
        case EYE_OUT_RECOVERED: obs.kind = ALERT_OBS_CAMERA_RECOVERED; break;
        default: break; /* OPEN */
        }
        alert_transition_t t = {0};
        if (alert_observe(&s_alert, &obs, &t) == ALERT_ACCEPTED) {
            shadow_log(&t, at_ms);
        }
    }
    const alert_transition_t d = alert_tick(&s_alert, at_ms);
    shadow_log(&d, at_ms);
    /* D-021: drowsiness over minutes, as the normal firmware would judge it (no sound here) */
    if (out == EYE_OUT_CLOSED) {
        drowsy_eye_closed(&s_drowsy, at_ms, s_dec.away_hold_expiries == expiries_before);
    } else if (out == EYE_OUT_OPEN || out == EYE_OUT_NO_FACE || out == EYE_OUT_FAULT_GARBLED) {
        drowsy_eye_opened(&s_drowsy, at_ms, s_dec.cancels != cancels_before);
    } else if (s_dec.away_hold_expiries != expiries_before) {
        drowsy_eye_uncount(&s_drowsy);
    }
    uint32_t yawn_ms = 0;
    if (yawn_frame(&s_yawn, a->broken || !pf->use_eyes ? -1.0f : a->p_yawn, at_ms, &yawn_ms)) {
        drowsy_yawn(&s_drowsy, at_ms);
        ESP_LOGI(TAG, "EVAL_YAWN ms=%u count=%u t=%llu", (unsigned)yawn_ms, (unsigned)s_yawn.yawns,
                 (unsigned long long)at_ms);
    }
    drowsy_frame(&s_drowsy, at_ms, a->face && pf->face, a->face && a->eye_ok && !a->broken && pf->cls != POSTURE_AWAY,
                 s_dec.eye == EYE_STATE_CLOSED);
    const drowsy_advice_t adv = drowsy_update(&s_drowsy, at_ms, s_dec.eye != EYE_STATE_CLOSED);
    if (adv.cue != DROWSY_CUE_NONE || adv.level != s_drowsy_level) {
        ESP_LOGI(TAG, "EVAL_DROWSY level=%d reasons=0x%02x cue=%s perclos=%.3f base=%.3f coverage=%.2f long=%u micro=%u t=%llu",
                 adv.level, (unsigned)adv.reasons, drowsy_cue_name(adv.cue), (double)adv.perclos,
                 (double)s_drowsy.base_perclos, (double)adv.coverage, (unsigned)adv.long_count,
                 (unsigned)adv.micro_count, (unsigned long long)at_ms);
        s_drowsy_level = adv.level;
    }
}

void detect_eval_run(void)
{
    ESP_LOGI(TAG, "EVAL_START cues=%u settle_ms=%u", (unsigned)(sizeof(CUES) / sizeof(CUES[0])), EVAL_SETTLE_MS);
    if (alert_output_init() != ESP_OK) {
        ESP_LOGE(TAG, "EVAL_ABORT reason=speaker_init");
        return;
    }
    face_eye_status_t st;
    const bool ok = face_eye_init(&st);
    ESP_LOGI(TAG, "DETECT_READY face_model=%s eye_model=%s selftest=%s worst_err=%.3f load_ms=%u",
             st.face_model_ok ? "ok" : "fail", st.eye_model_ok ? "ok" : "fail", st.selftest_ok ? "PASS" : "FAIL",
             (double)st.selftest_worst_err, st.load_ms);
    if (!ok) {
        ESP_LOGE(TAG, "EVAL_ABORT reason=models");
        return;
    }
    eye_calib_t calib;
    eye_calib_init(&calib, detect_service_calib_config(), now_ms());
    bool calibrated = false;
    bringup_camera_set_analyzer(detect_service_analyze_frame);
#if EVAL_BOTH_VIEWS
    bringup_camera_hold_wide(true); /* the calibration as in the firmware without zoom */
#endif
    QueueHandle_t q = bringup_camera_start(1U, false);
    if (q == NULL) {
        ESP_LOGE(TAG, "EVAL_ABORT reason=camera_start");
        return;
    }
    while (!atomic_load(&s_done)) {
        bringup_camera_event_t ev;
        if (xQueueReceive(q, &ev, pdMS_TO_TICKS(500)) != pdTRUE) {
            continue;
        }
        if (ev.kind == BRINGUP_CAMERA_INIT_FAILED) {
            ESP_LOGE(TAG, "EVAL_ABORT reason=camera_init raw_error=%d", ev.raw_error);
            return;
        }
        if (ev.kind != BRINGUP_CAMERA_FRAME || !ev.analysis.analyzed) {
            continue;
        }
        const bringup_frame_analysis_t *a = &ev.analysis;
        if (!calibrated && calib_step(&calib, a, ev.at_ms)) {
            calibrated = true;
            ESP_LOGI(TAG, "CALIB_MONITOR thr=%.3f at_ms=%llu", (double)calib.threshold, (unsigned long long)ev.at_ms);
            ESP_LOGI(TAG, "CALIB_POSTURE valid=%d d=%.1f cx=%.1f cy=%.1f pit=%.3f roll=%.1f at_ms=%llu",
                     calib.posture.valid ? 1 : 0, (double)calib.posture.base.d, (double)calib.posture.base.cx,
                     (double)calib.posture.base.cy, (double)calib.posture.base.pitch,
                     (double)calib.posture.base.roll_deg, (unsigned long long)ev.at_ms);
            shadow_start(&calib, ev.at_ms);
            xTaskCreate(cue_task, "eval_cue", 3072, NULL, 4, NULL);
        }
        /* D-020 class on the board, with the same rule as the normal firmware: N normal, A away, D nod, X somebody
         * else's face (D-028), - none */
        char pose_c = '-';
        posture_frame_t pf = {POSTURE_NORMAL, true, true, false};
        if (calibrated && a->face && !a->broken && posture_gate_config_valid(detect_service_posture_config())) {
            const posture_t pose = detect_service_posture_of(a);
            pf = posture_model_frame(&s_posture, detect_service_posture_config(), detect_service_posture_learn_config(),
                                     &pose, a->eye_ok, a->p_closed < eye_decision_open_below(&s_dec),
                                     eye_decision_closed_ms(&s_dec, ev.at_ms), ev.at_ms);
            pose_c = !pf.use_eyes ? 'X' : (pf.cls == POSTURE_AWAY ? 'A' : (pf.cls == POSTURE_NOD ? 'D' : 'N'));
            if (pf.use_eyes && pf.cls != POSTURE_AWAY) {
                bringup_camera_set_driver_place(s_posture.known[0].valid, a->eye_cx, a->eye_cy, a->eye_dist_px);
            }
        }
        const char lab = label_at(ev.at_ms);
        ESP_LOGI(TAG, "EVAL_FRAME t=%llu lab=%c face=%d eye_ok=%d p=%.3f pl=%.3f pr=%.3f broken=%d ms=%.1f d=%.1f "
                      "cx=%.1f cy=%.1f pit=%.3f mou=%.3f yaw=%.3f roll=%.1f pose=%c py=%.3f z=%.2f q=%.3f w=%.3f",
                 (unsigned long long)ev.at_ms, lab, a->face ? 1 : 0, a->eye_ok ? 1 : 0, (double)a->p_closed,
                 (double)a->p_left, (double)a->p_right, a->broken ? 1 : 0, (double)a->ms, (double)a->eye_dist_px,
                 (double)a->eye_cx, (double)a->eye_cy, (double)a->pitch, (double)a->mouth, (double)a->yaw,
                 (double)a->roll_deg, pose_c, (double)a->p_yawn, (double)a->zoom, (double)a->p_v2, (double)a->p_v4);
        if (calibrated) {
            shadow_frame(a, &pf, ev.at_ms); /* after EVAL_FRAME, so a frame's line comes before its decision */
#if CONFIG_BRINGUP_DETECT_EVAL_CAPTURE
            capture_step(ev.at_ms);
#endif
        }
    }
#if CONFIG_BRINGUP_DETECT_EVAL_CAPTURE
    ESP_LOGI(TAG, "EVAL_CROP_DONE samples=%u", s_crops_sent);
#endif
    ESP_LOGI(TAG, "EVAL_DONE");
    bringup_camera_request_stop();
}

#endif
