/* Feature 007 (D-026) and before: the real main/detect_service.c with the real decision components and the
 * real alert state machine, fed with made-up analysed frames. Only the edges are faked: the models
 * (face_eye), the alert task (alert_service: observations go straight into alert_logic) and ESP-IDF headers
 * (tests/host/fakes). gcc -std=c11 -Wall -Wextra -Werror. */
#include <stdio.h>
#include <string.h>

#include "alert_logic.h"
#include "alert_service.h"
#include "bringup_config.h"
#include "detect_service.h"
#include "face_eye.h"

int g_host_log = 0;
static int s_fail = 0;
#define CHECK(cond, msg)                                                   \
    do {                                                                   \
        if (!(cond)) {                                                     \
            printf("FAIL %s (line %d)\n", msg, __LINE__);                  \
            s_fail++;                                                      \
        }                                                                  \
    } while (0)

/* ---------------------------------------------------------------- fakes */
static uint64_t s_now;
static alert_state_t s_al;
static bool s_request;
#define MAX_CUES 64
static struct {
    alert_cue_t cue;
    bool heard; /* the alert task plays cues only while AWAKE or NO_FACE */
    uint64_t at_ms;
} s_cues[MAX_CUES];
static int s_ncues;
static int s_alarms;

bool face_eye_init(face_eye_status_t *status)
{
    memset(status, 0, sizeof *status);
    status->face_model_ok = status->eye_model_ok = status->selftest_ok = status->yawn_model_ok = true;
    return true;
}
void face_eye_reset(void) {}
void face_eye_analyze(const uint8_t *rgb565, unsigned width, unsigned height, face_eye_result_t *out)
{
    (void)rgb565;
    (void)width;
    (void)height;
    memset(out, 0, sizeof *out);
}
void bringup_camera_set_analyzer(bringup_frame_analyzer_t analyzer)
{
    (void)analyzer;
}
void alert_service_post(alert_obs_kind_t kind, alert_source_t source, const char *code, const char *cause)
{
    const alert_observation_t obs = {kind, s_now, source, code, cause};
    alert_transition_t t;
    (void)alert_observe(&s_al, &obs, &t);
    s_alarms += t.changed && t.to == ALERT_PHASE_ALARM;
}
void alert_service_cue(alert_cue_t cue)
{
    if (cue == ALERT_CUE_NONE || s_ncues == MAX_CUES) return;
    s_cues[s_ncues].cue = cue;
    s_cues[s_ncues].heard = s_al.phase == ALERT_PHASE_AWAKE || s_al.phase == ALERT_PHASE_NO_FACE;
    s_cues[s_ncues++].at_ms = s_now;
}
void alert_service_request_calibration(void)
{
    s_request = true;
}
bool alert_service_take_calibrate_request(void)
{
    const bool r = s_request;
    s_request = false;
    return r;
}

/* ---------------------------------------------------------------- driver */
#define FRAME_MS 60U

/* frames for len ms: face or not, p(closed), p(yawn) */
static void run(uint64_t len, bool face, float p, float p_yawn)
{
    for (const uint64_t end = s_now + len; s_now < end; s_now += FRAME_MS) {
        bringup_camera_event_t e;
        memset(&e, 0, sizeof e);
        e.kind = BRINGUP_CAMERA_FRAME;
        e.at_ms = s_now;
        e.valid = true;
        e.analysis.analyzed = true;
        e.analysis.face = face;
        e.analysis.eye_ok = face;
        e.analysis.p_closed = e.analysis.p_left = e.analysis.p_right = face ? p : 0.0f;
        e.analysis.p_yawn = face ? p_yawn : -1.0f;
        e.analysis.eye_dist_px = face ? 40.0f : 0.0f;
        e.analysis.eye_cx = 160.0f;
        e.analysis.eye_cy = 100.0f;
        e.analysis.pitch = 0.5f;
        detect_service_on_frame(&e);
        const alert_transition_t t = alert_tick(&s_al, s_now);
        s_alarms += t.changed && t.to == ALERT_PHASE_ALARM;
    }
}

static int count(alert_cue_t cue, int from, bool heard)
{
    int n = 0;
    for (int i = from; i < s_ncues; i++) n += s_cues[i].cue == cue && (!heard || s_cues[i].heard);
    return n;
}

/* answers the calibration cues like a driver: open eyes at p_open, closed at p_closed after CLOSE */
static void calibrate(float p_open, float p_closed)
{
    const int from = s_ncues;
    for (int i = 0; i < 400 && count(ALERT_CUE_CLOSE, from, false) == 0; i++) run(FRAME_MS, true, p_open, 0.0f);
    run(CALIB_CLOSED_MS + FRAME_MS, true, p_closed, 0.0f);
    run(CALIB_GRACE_MS + 2U * FRAME_MS, true, p_open, 0.0f);
}

static bool sounding(void)
{
    /* any buzzer edge in the next 1.2 s */
    alert_state_t s = s_al;
    for (uint64_t t = s_now; t < s_now + 1200U; t += 10U) {
        (void)alert_tick(&s, t);
        if (alert_pattern(&s, t).buzzer_on) return true;
    }
    return false;
}

static void yawn(void)
{
    run(3000, true, 0.05f, 0.95f);
    run(3000, true, 0.05f, 0.05f);
}

int main(void)
{
    const alert_config_t acfg = {ALERT_SUSPECT_MS, ALERT_ALARM_MS, ALERT_FAULT_REPEAT_MS, ALERT_TICK_MS,
                                 ALERT_ALARM_MAX_MS, ALERT_FACE_LOST_ALARM_MS};
    alert_init(&s_al, &acfg, 0);
    CHECK(detect_service_start(), "starts with working models");

    /* nobody there, then the driver sits down and calibrates */
    run(4000, false, 0.0f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_NO_FACE, "empty seat: NO_FACE");
    run(300, true, 0.05f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_AWAKE, "a face during the calibration ends NO_FACE (steady LED, cues audible)");
    run(4000, true, 0.95f, 0.0f);
    CHECK(s_alarms == 0 && s_al.phase == ALERT_PHASE_AWAKE, "closed eyes before the calibration ends: no eye alarm");
    int from = s_ncues;
    alert_service_request_calibration(); /* start over with a clean attempt */
    calibrate(0.05f, 0.55f);
    CHECK(count(ALERT_CUE_OPEN, from, true) == 1 && count(ALERT_CUE_CLOSE, from, true) == 1 &&
              count(ALERT_CUE_DONE, from, true) == 1 && count(ALERT_CUE_FAIL, from, false) == 0,
          "1 beep, 2 beeps, 3 beeps, all heard");
    CHECK(s_al.phase == ALERT_PHASE_AWAKE && s_alarms == 0, "awake after the calibration");

    /* personal threshold about 0.30: closed eyes behind glasses at 0.45 alarm, open eyes at 0.15 do not */
    run(3000, true, 0.15f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_AWAKE, "0.15 is open");
    run(1400, true, 0.45f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_SUSPECT, "closed 1.4 s: SUSPECT");
    run(300, true, 0.45f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_ALARM && s_alarms == 1 && sounding(), "closed 1.5 s: ALARM");

    /* the button is held while the alarm sounds: silent at once, cues heard, no alarm while calibrating */
    from = s_ncues;
    alert_service_request_calibration();
    run(FRAME_MS, true, 0.45f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_AWAKE && !sounding(), "D-026: the request ends the running alarm");
    run(2500, true, 0.45f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_AWAKE && s_alarms == 1, "eyes still read closed: no alarm while calibrating");
    CHECK(count(ALERT_CUE_OPEN, from, true) == 1, "the first cue is heard, not skipped");
    calibrate(0.10f, 0.90f);
    run(2000, true, 0.45f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_AWAKE, "new threshold 0.50: 0.45 is open now");
    run(1700, true, 0.70f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_ALARM && s_alarms == 2, "0.70 alarms under the new threshold");
    run(1000, true, 0.05f, 0.0f);

    /* eyes closed at the very moment the monitoring starts: the alarm still comes */
    alert_service_request_calibration();
    from = s_ncues;
    for (int i = 0; i < 400 && count(ALERT_CUE_CLOSE, from, false) == 0; i++) run(FRAME_MS, true, 0.05f, 0.0f);
    run(CALIB_CLOSED_MS + CALIB_GRACE_MS + ALERT_ALARM_MS + 500U, true, 0.95f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_ALARM && s_alarms == 3, "asleep since the CLOSE cue: ALARM once monitoring runs");
    run(1000, true, 0.05f, 0.0f);

    /* D-026: the signs of drowsiness of this trip survive a calibration. So far: three alarms (closures of
     * 1.5 s or more) in this trip, so level 2 has been reached and its cue played */
    CHECK(count(ALERT_CUE_REST1, 0, false) + count(ALERT_CUE_REST2, 0, false) > 0, "the alarms gave rest advice");
    from = s_ncues;
    alert_service_request_calibration();
    calibrate(0.05f, 0.95f);
    run(DROWSY_L2_REPEAT_MS + 5000U, true, 0.05f, 0.0f);
    CHECK(count(ALERT_CUE_REST2, from, true) >= 1, "level 2 goes on after the calibration (a new trip would be silent)");

    /* yawns count across a calibration too: 2 before, 1 after (with the older reasons still there, look at the
     * trip only through a fresh rest first) */
    run(DROWSY_REST_MS + 1000U, false, 0.0f, 0.0f);
    run(20000, true, 0.05f, 0.0f);
    from = s_ncues;
    yawn();
    yawn();
    run(5000, true, 0.05f, 0.0f);
    CHECK(count(ALERT_CUE_REST1, from, false) == 0, "after a rest: 2 yawns are not enough");
    alert_service_request_calibration();
    calibrate(0.05f, 0.95f);
    yawn();
    run(20000, true, 0.05f, 0.0f); /* level-1 advice comes 60 s after the start of a trip at the earliest */
    CHECK(count(ALERT_CUE_REST1, from, true) == 1, "the third yawn after a calibration: advice");

    /* face lost during an alarm (D-018), calibration asked for with nobody in view, then the driver is back */
    run(1700, true, 0.95f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_ALARM, "alarm again");
    run(8000, false, 0.0f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_FACE_LOST_ALARM, "face lost for 5 s after the alarm");
    from = s_ncues;
    alert_service_request_calibration();
    run(3000, false, 0.0f, 0.0f);
    calibrate(0.05f, 0.90f);
    CHECK(count(ALERT_CUE_OPEN, from, true) == 1 && count(ALERT_CUE_DONE, from, true) == 1,
          "the cues are heard after a face-lost alarm");
    CHECK(s_al.phase == ALERT_PHASE_AWAKE, "awake");

    /* D-025: nobody closes the eyes on cue: three failures, then a threshold from the open eyes */
    alert_service_request_calibration();
    from = s_ncues;
    for (int i = 0; i < 2000 && count(ALERT_CUE_FAIL, from, false) < 3; i++) run(FRAME_MS, true, 0.05f, 0.0f);
    CHECK(count(ALERT_CUE_FAIL, from, true) == 3, "three long beeps");
    run(2000, true, 0.05f, 0.0f);
    run(1700, true, 0.42f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_ALARM, "closed eyes behind glasses at 0.42 still alarm after a failed calibration");
    run(500, true, 0.05f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_AWAKE, "and stop when the eyes open");

    printf("DETECT_SERVICE_TESTS %s failures=%d alarms=%d cues=%d\n", s_fail ? "FAIL" : "PASS", s_fail, s_alarms, s_ncues);
    return s_fail ? 1 : 0;
}
