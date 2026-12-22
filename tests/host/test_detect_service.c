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
static bool s_models_ok = true;
static int s_resets;
static face_eye_result_t s_result; /* what the models say about the next picture */

bool face_eye_init(face_eye_status_t *status)
{
    memset(status, 0, sizeof *status);
    status->face_model_ok = status->selftest_ok = status->yawn_model_ok = true;
    status->eye_model_ok = s_models_ok;
    return s_models_ok;
}
void face_eye_reset(void)
{
    s_resets++;
}
void face_eye_analyze(const uint8_t *rgb565, unsigned width, unsigned height, face_eye_result_t *out)
{
    (void)rgb565;
    (void)width;
    (void)height;
    *out = s_result;
}
void bringup_camera_set_analyzer(bringup_frame_analyzer_t analyzer)
{
    (void)analyzer;
}
static bool s_place_known;
static float s_place_x;
void bringup_camera_set_driver_place(bool known, float cx, float cy, float eye_dist)
{
    (void)cy;
    (void)eye_dist;
    s_place_known = known;
    s_place_x = cx;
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

/* one picture: where the face is, in eye distances from the calibrated place */
typedef struct {
    bool broken, face;
    float p, p_yawn, dx, dy;
} pic_t;

static void frame(pic_t f)
{
    bringup_camera_event_t e;
    memset(&e, 0, sizeof e);
    e.kind = BRINGUP_CAMERA_FRAME;
    e.at_ms = s_now;
    e.valid = true;
    e.analysis.analyzed = true;
    e.analysis.broken = f.broken;
    e.analysis.face = f.face;
    e.analysis.eye_ok = f.face;
    e.analysis.p_closed = e.analysis.p_left = e.analysis.p_right = f.face ? f.p : 0.0f;
    e.analysis.p_yawn = f.face ? f.p_yawn : -1.0f;
    e.analysis.eye_dist_px = f.face ? 40.0f : 0.0f;
    e.analysis.eye_cx = 160.0f + 40.0f * f.dx;
    e.analysis.eye_cy = 100.0f + 40.0f * f.dy;
    e.analysis.pitch = 0.5f;
    detect_service_on_frame(&e);
    const alert_transition_t t = alert_tick(&s_al, s_now);
    s_alarms += t.changed && t.to == ALERT_PHASE_ALARM;
    s_now += FRAME_MS;
}

/* frames for len ms: face or not, p(closed), p(yawn) */
static void run(uint64_t len, bool face, float p, float p_yawn)
{
    for (const uint64_t end = s_now + len; s_now < end;) frame((pic_t){false, face, p, p_yawn, 0.0f, 0.0f});
}

/* the same with the face elsewhere */
static void run_at(uint64_t len, float p, float dx, float dy)
{
    for (const uint64_t end = s_now + len; s_now < end;) frame((pic_t){false, true, p, 0.0f, dx, dy});
}

/* a weak detection: a face for on pictures, then none for off pictures */
static void run_weak(uint64_t len, unsigned on, unsigned off, float p)
{
    unsigned i = 0;
    for (const uint64_t end = s_now + len; s_now < end; i++) frame((pic_t){false, i % (on + off) < on, p, 0.0f, 0.0f, 0.0f});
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

/* a fresh device */
static void boot(void)
{
    const alert_config_t acfg = {ALERT_SUSPECT_MS, ALERT_ALARM_MS, ALERT_FAULT_REPEAT_MS, ALERT_TICK_MS,
                                 ALERT_ALARM_MAX_MS, ALERT_FACE_LOST_ALARM_MS};
    s_now += 1000U;
    alert_init(&s_al, &acfg, s_now);
    s_ncues = 0;
    s_alarms = 0;
    s_request = false;
    detect_service_start();
}

static void test_trip(void)
{
    boot();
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

    /* the button is held while the alarm sounds: silent with the press, cues heard, no alarm while calibrating */
    from = s_ncues;
    alert_service_post(ALERT_OBS_ACK, ALERT_SRC_BUTTON, NULL, NULL);
    CHECK(!sounding(), "the press silences the alarm");
    run(2000, true, 0.45f, 0.0f);
    alert_service_request_calibration();
    run(CALIB_FACE_STEADY_MS + 2U * FRAME_MS, true, 0.45f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_AWAKE, "D-026: the first cue ends the alarm");
    run(1500, true, 0.45f, 0.0f);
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

}

/* an eye closure of ms at (dx, dy): an alarm within it? */
static bool closure_alarms(uint64_t ms, float p, float dx, float dy)
{
    const int before = s_alarms;
    run_at(ms, p, dx, dy);
    const bool alarmed = s_alarms > before;
    run_at(2000, 0.05f, dx, dy);
    return alarmed;
}

/* D-028, review of 2026-12-23 */
static void test_new_posture(void)
{
    boot();
    calibrate(0.05f, 0.90f);
    CHECK(closure_alarms(1800, 0.9f, 0.0f, 0.0f), "calibrated posture: alarm after 1.5 s");
    run_at(20000, 0.05f, 0.0f, 0.45f);
    CHECK(!closure_alarms(4000, 0.9f, 0.0f, 0.45f), "3 cm lower, not known yet: held back (D-020)");
    CHECK(closure_alarms(7500, 0.9f, 0.0f, 0.45f), "but never longer than 5 + 1.5 s");
    run_at(40000, 0.05f, 0.0f, 0.45f);
    CHECK(closure_alarms(1800, 0.9f, 0.0f, 0.45f), "a driving posture by now: alarm after 1.5 s");
    CHECK(closure_alarms(1800, 0.9f, 0.0f, 0.0f), "and in the calibrated one");
    CHECK(!closure_alarms(4000, 0.9f, 0.0f, 1.3f), "a look down at a phone is still held back");
    /* the camera was nudged: every face is far from the calibrated place */
    run_at(25000, 0.05f, 4.0f, 0.0f);
    CHECK(closure_alarms(1800, 0.9f, 4.0f, 0.0f), "camera moved: judged again after 20 s");
}

static void test_passenger(void)
{
    boot();
    calibrate(0.05f, 0.90f);
    run(2000, true, 0.05f, 0.0f);
    run(1800, true, 0.9f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_ALARM, "the driver sleeps: ALARM");
    run_at(10000, 0.05f, 5.0f, 0.0f); /* slumps out of view; the passenger's face with open eyes is all that is left */
    CHECK(s_al.phase == ALERT_PHASE_ALARM && sounding(), "a passenger's open eyes do not end it");
    run(500, true, 0.05f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_AWAKE, "the driver's do");
    const int before = s_alarms;
    run_at(10000, 0.9f, 5.0f, 0.0f);
    CHECK(s_alarms == before && s_al.phase == ALERT_PHASE_AWAKE, "a sleeping passenger is not the driver");
    CHECK(s_place_known && s_place_x == 160.0f, "and his place is not the driver's (face zoom)");
    run_at(1000, 0.05f, 0.3f, 0.0f);
    CHECK(s_place_known && s_place_x == 172.0f, "the driver's place follows the driver");
}

static void test_weak_detection(void)
{
    /* a face in every third picture is enough to calibrate and to alarm */
    boot();
    const int c0 = s_ncues;
    for (int i = 0; i < 400 && count(ALERT_CUE_CLOSE, c0, false) == 0; i++) run_weak(3U * FRAME_MS, 1, 2, 0.05f);
    run_weak(CALIB_CLOSED_MS + FRAME_MS, 1, 2, 0.9f);
    run_weak(CALIB_GRACE_MS + 6U * FRAME_MS, 1, 2, 0.05f);
    CHECK(count(ALERT_CUE_DONE, c0, true) == 1, "calibrates with a face in every third picture");
    run_weak(2400, 1, 2, 0.9f);
    CHECK(s_al.phase == ALERT_PHASE_ALARM, "and alarms");

    /* so weak that the calibration never begins: the default threshold instead of nothing */
    boot();
    run_weak(19000, 5, 9, 0.05f);
    CHECK(count(ALERT_CUE_FAIL, 0, false) == 0 && count(ALERT_CUE_OPEN, 0, false) == 0, "never steady");
    run_weak(4000, 5, 9, 0.05f);
    CHECK(count(ALERT_CUE_FAIL, 0, true) == 1, "20 s: the long beep says that nothing was measured");
    run_weak(6000, 5, 9, 0.95f);
    CHECK(s_al.phase == ALERT_PHASE_ALARM, "eyes closed: ALARM with the default threshold");

    /* a new calibration that cannot begin leaves everything as it was */
    boot();
    calibrate(0.05f, 0.45f); /* threshold 0.25 */
    run(2000, true, 0.05f, 0.0f);
    int from = s_ncues;
    alert_service_request_calibration();
    run_weak(4000, 5, 9, 0.05f);
    run_weak(6000, 5, 9, 0.45f);
    CHECK(s_al.phase == ALERT_PHASE_ALARM, "waiting for steady eyes: the threshold in use still alarms");
    run_weak(12000, 5, 9, 0.05f);
    CHECK(count(ALERT_CUE_FAIL, from, false) == 1 && count(ALERT_CUE_OPEN, from, false) == 0, "given up after 20 s");
    run(2000, true, 0.05f, 0.0f);
    CHECK(closure_alarms(1800, 0.45f, 0.0f, 0.0f), "still the personal threshold");

    /* asked for with nobody in view, the driver comes back a minute later: no surprise calibration */
    from = s_ncues;
    alert_service_request_calibration();
    run(60000, false, 0.0f, 0.0f);
    run(3000, true, 0.05f, 0.0f);
    CHECK(count(ALERT_CUE_OPEN, from, false) == 0, "an old request is not carried out");
    CHECK(closure_alarms(1800, 0.45f, 0.0f, 0.0f), "monitoring goes on");

    /* between the attempts of a new calibration the eyes are watched */
    from = s_ncues;
    alert_service_request_calibration();
    for (int i = 0; i < 400 && count(ALERT_CUE_FAIL, from, false) == 0; i++) run(FRAME_MS, true, 0.05f, 0.0f);
    CHECK(count(ALERT_CUE_FAIL, from, true) == 1, "eyes not closed on cue: fails");
    const int before = s_alarms;
    run(1900, true, 0.45f, 0.0f);
    CHECK(s_alarms == before + 1, "asleep right after it: ALARM");
    /* asleep the whole time: nothing can be measured, but the pause between two attempts is watched */
    run(30000, true, 0.05f, 0.0f);
    alert_service_request_calibration();
    from = s_ncues;
    for (int i = 0; i < 400 && count(ALERT_CUE_FAIL, from, false) == 0; i++) run(FRAME_MS, true, 0.45f, 0.0f);
    const int asleep = s_alarms;
    run(1900, true, 0.45f, 0.0f);
    CHECK(s_alarms == asleep + 1, "eyes closed since before the attempt: ALARM in the pause");
}

static void test_close_levels(void)
{
    /* glasses in bad light: open 0.30, closed 0.46. The usual hysteresis would put "open again" at 0.28 */
    boot();
    calibrate(0.30f, 0.46f);
    run(2000, true, 0.30f, 0.0f);
    for (int i = 0; i < 10; i++) {
        run(180, true, 0.46f, 0.0f);
        run(3000, true, 0.30f, 0.0f);
    }
    CHECK(s_alarms == 0 && s_al.phase == ALERT_PHASE_AWAKE, "a blink ends when the eyes are open again");
    CHECK(closure_alarms(1800, 0.46f, 0.0f, 0.0f), "and closed eyes alarm");
}

static void test_button_and_faults(void)
{
    /* the request arrives with a picture without a face while the alarm runs */
    boot();
    calibrate(0.05f, 0.90f);
    run(2000, true, 0.05f, 0.0f);
    run(1800, true, 0.9f, 0.0f);
    int from = s_ncues;
    alert_service_request_calibration();
    run(FRAME_MS, false, 0.0f, 0.0f);
    calibrate(0.05f, 0.90f);
    CHECK(count(ALERT_CUE_OPEN, from, true) == 1 && count(ALERT_CUE_CLOSE, from, true) == 1 &&
              count(ALERT_CUE_DONE, from, true) == 1, "all cues heard");

    /* held during a camera fault: meant for the sound */
    alert_service_post(ALERT_OBS_CAMERA_FAULT, ALERT_SRC_CAMERA, "CAMERA_RECOVERING", "frame_timeout");
    alert_service_request_calibration();
    s_now += 20000U;
    alert_service_post(ALERT_OBS_CAMERA_RECOVERED, ALERT_SRC_CAMERA, NULL, NULL);
    detect_service_camera_recovered(s_now);
    from = s_ncues;
    run(3000, true, 0.05f, 0.0f);
    CHECK(count(ALERT_CUE_OPEN, from, false) == 0, "no calibration when the camera comes back");
    CHECK(closure_alarms(1800, 0.9f, 0.0f, 0.0f), "monitoring at once, with the threshold of before");

    /* the eyes were closed when the camera failed: the closure is not continued over the gap */
    run(1000, true, 0.9f, 0.0f);
    alert_service_post(ALERT_OBS_CAMERA_FAULT, ALERT_SRC_CAMERA, "CAMERA_RECOVERING", "frame_timeout");
    s_now += 5000U;
    alert_service_post(ALERT_OBS_CAMERA_RECOVERED, ALERT_SRC_CAMERA, NULL, NULL);
    detect_service_camera_recovered(s_now);
    const int before = s_alarms;
    run(1200, true, 0.9f, 0.0f);
    CHECK(s_alarms == before && s_al.phase == ALERT_PHASE_SUSPECT, "still closed: counted from the first new picture");
    run(600, true, 0.9f, 0.0f);
    CHECK(s_alarms == before + 1, "and alarms");
    run(1000, true, 0.05f, 0.0f);

    /* a model that does not work: a camera fault from the start, and again after each camera recovery */
    s_models_ok = false;
    boot();
    CHECK(s_al.phase == ALERT_PHASE_CAMERA_FAULT, "no models: fault at the start");
    run(5000, true, 0.95f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_CAMERA_FAULT && s_ncues == 0, "no calibration, no decisions");
    alert_service_post(ALERT_OBS_CAMERA_RECOVERED, ALERT_SRC_CAMERA, NULL, NULL);
    detect_service_camera_recovered(s_now);
    CHECK(s_al.phase == ALERT_PHASE_CAMERA_FAULT, "a camera restart does not repair the models");
    s_models_ok = true;
}

static void test_yawn_gaps(void)
{
    boot();
    calibrate(0.05f, 0.90f);
    run(70000, true, 0.05f, 0.0f); /* level-1 advice needs a minute */
    const int from = s_ncues;
    for (int i = 0; i < 4; i++) { /* two single pictures with an open mouth, nothing in between */
        run(FRAME_MS, true, 0.05f, 0.95f);
        run(1800, false, 0.0f, 0.0f);
        run(FRAME_MS, true, 0.05f, 0.95f);
        run(5000, true, 0.05f, 0.05f);
    }
    CHECK(count(ALERT_CUE_REST1, from, false) == 0, "not a yawn");
    for (int i = 0; i < 3; i++) yawn();
    run(1000, true, 0.05f, 0.0f);
    CHECK(count(ALERT_CUE_REST1, from, true) == 1, "three real ones: advice");
}

static void test_analyzer(void)
{
    static const uint8_t px[4] = {0};
    bringup_frame_analysis_t a = {0};
    s_result = (face_eye_result_t){.face = true, .eye_ok = true, .mode = 2, .p_closed = 0.5f, .p_left = 0.4f, .p_right = 0.6f,
                                   .eye_dist_px = 30.0f, .ms = 60.0f, .eye_cx = 1.0f, .eye_cy = 2.0f, .pitch = 3.0f,
                                   .mouth = 4.0f, .yaw = 5.0f, .roll_deg = 6.0f, .p_yawn = 0.7f};
    s_resets = 0;
    detect_service_analyze_frame(px, 1, 1, 7, &a);
    detect_service_analyze_frame(px, 1, 1, 7, &a);
    CHECK(s_resets == 1, "a new camera worker or zoom window: the old face track is dropped once");
    detect_service_analyze_frame(px, 1, 1, 8, &a);
    CHECK(s_resets == 2, "and with the next one again");
    CHECK(a.face && a.eye_ok && !a.broken && a.mode == 2 && a.p_closed == 0.5f && a.p_left == 0.4f && a.p_right == 0.6f &&
              a.eye_dist_px == 30.0f && a.ms == 60.0f && a.eye_cx == 1.0f && a.eye_cy == 2.0f && a.pitch == 3.0f &&
              a.mouth == 4.0f && a.yaw == 5.0f && a.roll_deg == 6.0f && a.p_yawn == 0.7f,
          "every number of the analysis arrives");
}

int main(void)
{
    test_trip();
    const int alarms = s_alarms, cues = s_ncues;
    test_new_posture();
    test_passenger();
    test_weak_detection();
    test_close_levels();
    test_button_and_faults();
    test_yawn_gaps();
    test_analyzer();
    printf("DETECT_SERVICE_TESTS %s failures=%d alarms=%d cues=%d\n", s_fail ? "FAIL" : "PASS", s_fail, alarms, cues);
    return s_fail ? 1 : 0;
}
