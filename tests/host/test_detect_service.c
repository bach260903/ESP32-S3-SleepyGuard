/* Feature 007 (D-026) and before: the real main/detect_service.c with the real decision components and the
 * real alert state machine, fed with made-up analysed frames. Only the edges are faked: the models
 * (face_eye), the alert task (alert_service: observations go straight into alert_logic) and ESP-IDF headers
 * (tests/host/fakes). gcc -std=c11 -Wall -Wextra -Werror. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "alert_logic.h"
#include "alert_service.h"
#include "bringup_config.h"
#include "detect_service.h"
#include "face_eye.h"
#include "trip_service.h"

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

static bool s_live;
bool alert_service_live(void)
{
    return s_live;
}
alert_phase_t alert_service_phase(void)
{
    return s_al.phase;
}

/* feature 010: what the trip recorder would get */
static unsigned s_trip_frames, s_trip_closed, s_trip_away, s_trip_ev[8];
static uint32_t s_trip_a, s_trip_d;
void trip_service_frame(const trip_frame_t *f, uint64_t at_ms)
{
    (void)at_ms;
    s_trip_frames++;
    s_trip_closed += f->closed;
    s_trip_away += f->away;
}
void trip_service_event(trip_event_t code, uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    (void)b;
    (void)c;
    s_trip_ev[code]++;
    s_trip_a = a;
    s_trip_d = d;
}

/* ---------------------------------------------------------------- driver */
#define FRAME_MS 60U

static float s_yaw;  /* how far the head is turned */
static float s_near; /* then the eyes are this share of their distance apart, the nose as far below them (0: 1) */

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
    const float near = s_near > 0.0f ? s_near : 1.0f;
    e.analysis.eye_dist_px = f.face ? 40.0f * near : 0.0f;
    e.analysis.eye_cx = 160.0f + 40.0f * f.dx;
    e.analysis.eye_cy = 100.0f + 40.0f * f.dy;
    e.analysis.pitch = 0.5f / near;
    e.analysis.yaw = 0.04f + s_yaw;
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

/* asks for a calibration and answers its cues like a driver: open eyes at p_open, closed at p_closed after CLOSE */
static void calibrate(float p_open, float p_closed)
{
    const int from = s_ncues;
    alert_service_request_calibration();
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

/* an eye closure of ms at (dx, dy): an alarm within it? */
static bool closure_alarms(uint64_t ms, float p, float dx, float dy)
{
    const int before = s_alarms;
    run_at(ms, p, dx, dy);
    const bool alarmed = s_alarms > before;
    run_at(2000, 0.05f, dx, dy);
    return alarmed;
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
    /* nobody there, then the driver sits down and asks for a calibration at once */
    run(4000, false, 0.0f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_NO_FACE, "empty seat: NO_FACE");
    run(300, true, 0.05f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_AWAKE, "a face before the watch starts ends NO_FACE (steady LED, cues audible)");
    run(1700, true, 0.95f, 0.0f);
    CHECK(s_alarms == 0 && s_al.phase == ALERT_PHASE_AWAKE, "closed eyes before the watch starts: no eye alarm");
    int from = s_ncues;
    calibrate(0.05f, 0.35f);
    CHECK(count(ALERT_CUE_OPEN, from, true) == 1 && count(ALERT_CUE_CLOSE, from, true) == 1 &&
              count(ALERT_CUE_DONE, from, true) == 1 && count(ALERT_CUE_FAIL, from, false) == 0,
          "1 beep, 2 beeps, 3 beeps, all heard");
    CHECK(s_al.phase == ALERT_PHASE_AWAKE && s_alarms == 0, "awake after the calibration");

    /* personal threshold 0.23: closed eyes behind glasses at 0.45 alarm, open eyes at 0.15 do not */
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
    run(2000, true, 0.28f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_AWAKE, "new threshold 0.58: 0.28 is open now");
    run(3900, true, 0.70f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_SUSPECT && s_alarms == 1, "D-035: 0.70 is closed under the new threshold, but not surely (0.77)");
    run(200, true, 0.70f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_ALARM && s_alarms == 2, "it alarms after 4 s");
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

    /* D-034: nobody closes the eyes on cue: three failures, and everything is as it was before */
    calibrate(0.05f, 0.45f);
    run(1700, true, 0.42f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_ALARM, "closed eyes behind glasses at 0.42 alarm with measured levels");
    run(500, true, 0.05f, 0.0f);
    alert_service_request_calibration();
    from = s_ncues;
    for (int i = 0; i < 2000 && count(ALERT_CUE_FAIL, from, false) < 3; i++) run(FRAME_MS, true, 0.05f, 0.0f);
    CHECK(count(ALERT_CUE_FAIL, from, true) == 3, "three long beeps");
    run(1700, true, 0.42f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_ALARM, "and they still do after a failed calibration, at once");
    run(500, true, 0.05f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_AWAKE, "and stop when the eyes open");
    run(20000, true, 0.05f, 0.0f);
    CHECK(count(ALERT_CUE_FAIL, from, false) == 3 && count(ALERT_CUE_DONE, from, false) == 0, "no more beeps");
}

/* D-034: the watch starts by itself, nobody has to do anything */
static void test_start(void)
{
    boot();
    run(4000, false, 0.0f, 0.0f);
    run(2900, true, 0.05f, 0.0f);
    CHECK(s_ncues == 0, "sits down: not a sound yet");
    run(200, true, 0.05f, 0.0f);
    CHECK(s_ncues == 1 && count(ALERT_CUE_DONE, 0, true) == 1, "still for 3 s: 3 beeps, watching");
    CHECK(s_alarms == 0, "no alarm");
    run(1700, true, 0.95f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_ALARM && s_alarms == 1, "closed eyes: ALARM after 1.5 s");
    run(500, true, 0.05f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_AWAKE, "opened: over");
    /* open eyes behind glasses, lowered to a screen: half closed, not closed */
    run(20000, true, 0.45f, 0.0f);
    CHECK(s_alarms == 1 && s_al.phase == ALERT_PHASE_AWAKE, "readings of 0.45 are open eyes");
    run(180000, true, 0.45f, 0.0f);
    run(20000, true, 0.62f, 0.0f);
    CHECK(s_alarms == 1, "the threshold makes room: 0.62 is open for them");
    CHECK(closure_alarms(1800, 0.95f, 0.0f, 0.0f), "closed eyes alarm as before");
    CHECK(count(ALERT_CUE_OPEN, 0, false) + count(ALERT_CUE_CLOSE, 0, false) + count(ALERT_CUE_FAIL, 0, false) == 0, "never a cue to follow");
    /* away and back: no beeps again */
    const int from = s_ncues;
    run(30000, false, 0.0f, 0.0f);
    run(10000, true, 0.05f, 0.0f);
    CHECK(count(ALERT_CUE_DONE, from, false) == 0, "comes back: watched at once, no beeps");
    CHECK(closure_alarms(1800, 0.95f, 0.0f, 0.0f), "and alarmed");

    /* asleep from the start: not a start in 3 s, but no sleep without an alarm either */
    boot();
    run(14000, true, 0.95f, 0.0f);
    CHECK(s_alarms == 0 && s_ncues == 0, "eyes closed since the start");
    run(3000, true, 0.95f, 0.0f);
    CHECK(s_alarms == 1, "ALARM 1.5 s after the watch began without him");

    /* first seen while sitting down, small and to the side (start 16 of 2026-12-23): no stranger when he has sat down */
    boot();
    s_near = 0.55f; /* 22 px, 40 px when he sits */
    run_at(4000, 0.30f, 1.5f, -0.4f);
    CHECK(count(ALERT_CUE_DONE, 0, true) == 1, "started, too early");
    s_near = 0.0f;
    run_at(1000, 0.05f, -0.6f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_AWAKE, "the driver, not somebody else");
    CHECK(closure_alarms(7000, 0.95f, -0.6f, 0.0f), "asleep in the new place at once: ALARM within 6.5 s");
    CHECK(s_al.phase == ALERT_PHASE_AWAKE, "never an empty seat");
    run_at(40000, 0.05f, -0.6f, 0.0f);
    CHECK(closure_alarms(1800, 0.95f, -0.6f, 0.0f), "his driving posture by now: ALARM after 1.5 s");

    /* restless at the start: watched after 15 s without a posture, and the posture is there as soon as he sits still */
    boot();
    for (int i = 0; i < 8; i++) run_at(2000, 0.05f, i % 2 ? 1.0f : -1.0f, 0.0f);
    CHECK(count(ALERT_CUE_DONE, 0, true) == 1, "15 s: watching");
    run(5000, true, 0.05f, 0.0f);
    CHECK(!closure_alarms(4000, 0.95f, 0.0f, 1.3f), "a look down at a phone is held back again");

    /* another face, asleep, right after the start: the driver's threshold is his own */
    boot();
    run(4000, true, 0.05f, 0.0f);
    run_at(15000, 0.95f, 5.0f, 0.0f);
    run(300, true, 0.05f, 0.0f);
    CHECK(closure_alarms(4200, 0.70f, 0.0f, 0.0f), "closed eyes that read 0.70 alarm");

    /* asleep with closed eyes that read only 0.70: the alarm goes on for its whole minute */
    run(120000, true, 0.05f, 0.0f);
    run(ALERT_ALARM_MAX_MS, true, 0.70f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_ALARM, "a minute asleep is not the new open");
    run(1000, true, 0.05f, 0.0f);

    /* the button before the watch has started: the calibration, and if nobody follows it the start as usual */
    boot();
    run(1000, true, 0.05f, 0.0f);
    int cue = s_ncues;
    calibrate(0.05f, 0.90f);
    CHECK(count(ALERT_CUE_DONE, cue, true) == 1, "3 beeps once");
    run(20000, true, 0.05f, 0.0f);
    CHECK(count(ALERT_CUE_DONE, cue, false) == 1, "not twice");
    CHECK(closure_alarms(1800, 0.95f, 0.0f, 0.0f), "watching");
    boot();
    run(1000, true, 0.05f, 0.0f);
    alert_service_request_calibration();
    for (int i = 0; i < 2000 && count(ALERT_CUE_FAIL, 0, false) < 3; i++) run(FRAME_MS, true, 0.05f, 0.0f);
    CHECK(count(ALERT_CUE_FAIL, 0, true) == 3, "not followed");
    run(4000, true, 0.05f, 0.0f);
    CHECK(count(ALERT_CUE_DONE, 0, true) == 1, "then it starts by itself");
    CHECK(closure_alarms(1800, 0.95f, 0.0f, 0.0f), "watching all the same");
}

/* D-035: readings above the threshold that are not those of closed eyes */
static void test_doubt(void)
{
    boot();
    run(30000, true, 0.05f, 0.0f);
    /* half-open eyes behind glasses, the driver leans back: 0.66, the threshold is 0.57 and sure is 0.78 */
    CHECK(!closure_alarms(3900, 0.66f, 0.0f, 0.0f), "0.66 for 3.9 s: no alarm");
    CHECK(closure_alarms(4200, 0.66f, 0.0f, 0.0f), "for 4.1 s: ALARM");
    CHECK(closure_alarms(1600, 0.95f, 0.0f, 0.0f), "closed eyes: ALARM after 1.5 s as ever");
    run(3000, true, 0.66f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_AWAKE, "in doubt for 3 s: not even the short beeps");
    run(2000, true, 0.05f, 0.0f);
    /* one eye reads closed and the other open, both jump about: 0.4 to 0.95, 0.68 in the mean (live log of 2026-12-23) */
    const int before = s_alarms;
    int beeps = 0;
    srand(35);
    for (int i = 0; i < 100; i++) {
        for (int k = 0; k < 40; k++) {
            run(FRAME_MS, true, 0.50f + 0.36f * (float)(rand() % 1000) / 1000.0f, 0.0f);
            beeps += s_al.phase == ALERT_PHASE_SUSPECT;
        }
        run(600, true, 0.05f, 0.0f);
    }
    CHECK(s_alarms == before && beeps == 0, "2.4 s of it, a hundred times: not a sound");
    /* the open eyes read higher and higher: the sure level goes up with the threshold */
    run(150000, true, 0.45f, 0.0f);
    CHECK(!closure_alarms(3000, 0.82f, 0.0f, 0.0f), "open eyes read 0.45: 0.82 is in doubt now (0.73, sure from 0.84 on)");
    CHECK(closure_alarms(1700, 0.93f, 0.0f, 0.0f), "closed eyes are not");
    /* they are no signs of drowsiness either */
    boot();
    run(60000, true, 0.05f, 0.0f);
    for (int i = 0; i < 40; i++) {
        run(1200, true, 0.66f, 0.0f);
        run(5000, true, 0.05f, 0.0f);
    }
    for (int i = 0; i < 40; i++) {
        run(360, true, 0.90f, 0.0f);
        run(840, true, 0.62f, 0.0f);
        run(5000, true, 0.05f, 0.0f);
    }
    CHECK(count(ALERT_CUE_REST1, 0, false) + count(ALERT_CUE_REST2, 0, false) == 0,
          "40 of 1.2 s each, 40 more that begin like a blink: no rest advice");
    for (int i = 0; i < 6; i++) {
        run(1200, true, 0.95f, 0.0f);
        run(5000, true, 0.05f, 0.0f);
    }
    CHECK(count(ALERT_CUE_REST1, 0, false) + count(ALERT_CUE_REST2, 0, false) > 0, "6 real ones: rest advice");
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
    /* sleepy from the start in a posture that is not known yet, open eyes behind glasses misread now and then:
     * the closures are heard before long (second review, 2026-12-23) */
    boot();
    calibrate(0.05f, 0.90f);
    int heard = 0;
    for (int i = 0; i < 20; i++) {
        for (int j = 0; j < 150; j++) run_at(FRAME_MS, j % 7 ? 0.05f : 0.6f, 0.0f, 0.45f);
        heard += closure_alarms(3000, 0.9f, 0.0f, 0.45f);
    }
    CHECK(heard >= 17, "3 cm lower and sleepy: all but the first closures alarm");
    /* found again far down, asleep: as before D-028, not after 20 s */
    boot();
    calibrate(0.05f, 0.90f);
    run(600, false, 0.0f, 0.0f);
    CHECK(closure_alarms(7000, 0.9f, 0.0f, 3.2f), "head far down with closed eyes: alarm within 6.5 s");
    boot();
    calibrate(0.05f, 0.90f);
    /* the camera was nudged: every face is far from the calibrated place */
    run_at(25000, 0.05f, 4.0f, 0.0f);
    CHECK(closure_alarms(1800, 0.9f, 4.0f, 0.0f), "camera moved: judged again after 20 s");
}

/* D-030: behind glasses open eyes read as closed when the head is turned */
static void test_turned_head(void)
{
    boot();
    calibrate(0.05f, 0.90f);
    run(3000, true, 0.05f, 0.0f);
    for (int i = 0; i < 5; i++) {
        s_yaw = i % 2 ? 0.45f : -0.40f;
        CHECK(!closure_alarms(4000, 0.7f, 0.5f, 0.0f), "4 s into the mirror: silent");
        CHECK(s_al.phase == ALERT_PHASE_AWAKE, "not even SUSPECT");
        s_yaw = 0.0f;
        run(6000, true, 0.05f, 0.0f);
    }
    s_yaw = 0.45f;
    CHECK(closure_alarms(7000, 0.7f, 0.5f, 0.0f), "but never longer than 5 + 1.5 s");
    s_yaw = 0.0f;
    run(3000, true, 0.05f, 0.0f);
    /* falls asleep looking ahead, then the head rolls to the side */
    const int before = s_alarms;
    run(800, true, 0.9f, 0.0f);
    s_yaw = 0.45f;
    run_at(900, 0.7f, 0.5f, 0.0f);
    CHECK(s_alarms == before + 1, "eyes closed before the head turned: ALARM after 1.5 s");
    s_yaw = 0.0f;
    run(1000, true, 0.05f, 0.0f);
    /* turned so far that the eyes are half as far apart: it was taken for a passenger (run of 2026-12-23) */
    s_yaw = 0.60f;
    s_near = 0.45f;
    run_at(5000, 0.2f, 0.3f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_AWAKE, "still the driver, not an empty seat");
    CHECK(closure_alarms(7000, 0.75f, 0.3f, 0.0f), "asleep like that: ALARM within 6.5 s");
    s_yaw = s_near = 0.0f;
    run(1000, true, 0.05f, 0.0f);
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
    CHECK(s_alarms == before && s_al.phase == ALERT_PHASE_NO_FACE, "a sleeping passenger is not the driver: nobody there");
    CHECK(s_place_known && s_place_x == 160.0f, "and his place is not the driver's (face zoom)");
    run_at(1000, 0.05f, 0.3f, 0.0f);
    CHECK(s_place_known && s_place_x == 172.0f, "the driver's place follows the driver");
    CHECK(s_al.phase == ALERT_PHASE_AWAKE, "who is back");

    /* leaves the seat with a blink on the last pictures, awake passenger in view: like leaving without one */
    for (int passenger = 0; passenger < 2; passenger++) {
        run(5000, true, 0.05f, 0.0f);
        run(120, true, 0.9f, 0.0f);
        passenger ? run_at(3000, 0.05f, 5.0f, 0.0f) : run(3000, false, 0.0f, 0.0f);
        CHECK(s_al.phase == ALERT_PHASE_NO_FACE || s_al.phase == ALERT_PHASE_FACE_LOST_ALARM, "the closure ends with the face");
        passenger ? run_at(7000, 0.05f, 5.0f, 0.0f) : run(7000, false, 0.0f, 0.0f);
        CHECK(s_al.phase != ALERT_PHASE_ALARM && s_al.phase != ALERT_PHASE_SUSPECT, "no alarm goes on");
        run(1000, true, 0.05f, 0.0f);
    }
    /* bends down for a while, eyes lowered on the way */
    const int bent = s_alarms;
    run(5000, true, 0.05f, 0.0f);
    run(300, true, 0.9f, 0.0f);
    run_at(300, 0.9f, 0.0f, 1.2f);
    run_at(15000, 0.05f, 5.0f, 0.0f);
    CHECK(s_alarms == bent && s_al.phase == ALERT_PHASE_NO_FACE, "the hold does not run on with the passenger's face");
    run(1000, true, 0.05f, 0.0f);

    /* the passenger yawns: not the driver's yawns */
    boot();
    calibrate(0.05f, 0.90f);
    int from = s_ncues;
    run(70000, true, 0.05f, 0.0f);
    for (int i = 0; i < 3; i++) {
        for (const uint64_t end = s_now + 3000U; s_now < end;) frame((pic_t){false, true, 0.05f, 0.95f, 5.0f, 0.0f});
        run(3000, true, 0.05f, 0.05f);
    }
    CHECK(count(ALERT_CUE_REST1, from, false) == 0, "a yawning passenger: no advice for the driver");
    for (int i = 0; i < 3; i++) yawn();
    CHECK(count(ALERT_CUE_REST1, from, false) == 1, "the driver's own three: advice");

    /* the driver is out for a moment: the advice waits for him, the passenger does not get it */
    for (int i = 0; i < 2; i++) (void)closure_alarms(1800, 0.9f, 0.0f, 0.0f);
    run(5000, true, 0.05f, 0.0f);
    CHECK(count(ALERT_CUE_REST2, from, false) == 1, "two microsleeps: level 2");
    const uint64_t due = s_cues[s_ncues - 1].at_ms + DROWSY_L2_REPEAT_MS;
    run(due - 8000U - s_now, true, 0.05f, 0.0f);
    from = s_ncues;
    run_at(15000, 0.05f, 5.0f, 0.0f);
    CHECK(count(ALERT_CUE_REST2, from, false) == 0, "due, but only the passenger is there");
    run(3000, true, 0.05f, 0.0f);
    CHECK(count(ALERT_CUE_REST2, from, true) == 1, "the driver is back: now");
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

    /* so weak that nobody ever seems to sit still: watched all the same */
    boot();
    run_weak(14500, 5, 9, 0.05f);
    CHECK(s_ncues == 0, "never 3 s in one go");
    run_weak(1500, 5, 9, 0.05f);
    CHECK(s_ncues == 1 && count(ALERT_CUE_DONE, 0, true) == 1, "15 s: 3 beeps, watching");
    run_weak(6000, 5, 9, 0.95f);
    CHECK(s_al.phase == ALERT_PHASE_ALARM, "eyes closed: ALARM");

    /* a new calibration that cannot begin leaves everything as it was */
    boot();
    calibrate(0.05f, 0.45f); /* threshold 0.29 */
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

    /* asked for again in the middle of an attempt, then the face is only seen now and then: the eyes are watched */
    boot();
    calibrate(0.05f, 0.45f);
    run(2000, true, 0.05f, 0.0f);
    alert_service_request_calibration();
    from = s_ncues;
    for (int i = 0; i < 100 && count(ALERT_CUE_OPEN, from, false) == 0; i++) run(FRAME_MS, true, 0.05f, 0.0f);
    alert_service_request_calibration();
    run_weak(6000, 5, 9, 0.45f);
    CHECK(s_al.phase == ALERT_PHASE_ALARM, "a second request ends the attempt: monitoring until the next beep");
}

/* a closure that a calibration cuts off is no microsleep */
static void test_cut_closure(void)
{
    boot();
    calibrate(0.05f, 0.90f);
    run(70000, true, 0.05f, 0.0f);
    const int from = s_ncues;
    for (int i = 0; i < 4; i++) {
        run(1000, true, 0.9f, 0.0f); /* closed for 1 s when the first beep comes; it would count from 1 s on */
        alert_service_request_calibration();
        const int cue = s_ncues;
        for (int j = 0; j < 100 && count(ALERT_CUE_OPEN, cue, false) == 0; j++) run(FRAME_MS, true, 0.9f, 0.0f);
        calibrate(0.05f, 0.90f);
        run(3000, true, 0.05f, 0.0f);
    }
    CHECK(count(ALERT_CUE_REST1, from, false) + count(ALERT_CUE_REST2, from, false) == 0,
          "closures cut by a calibration give no advice");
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
    /* levels this close: a single open reading is noise, two are not */
    int before = s_alarms;
    for (int i = 0; i < 4; i++) {
        run(400, true, 0.46f, 0.0f);
        run(FRAME_MS, true, 0.30f, 0.0f);
    }
    CHECK(s_alarms == before + 1, "one open reading now and then does not hide a closure");
    run(2U * FRAME_MS, true, 0.30f, 0.0f);
    CHECK(s_al.phase == ALERT_PHASE_AWAKE, "two in a row end the alarm");
    /* and the levels survive a restart of the camera */
    alert_service_post(ALERT_OBS_CAMERA_FAULT, ALERT_SRC_CAMERA, "CAMERA_RECOVERING", "frame_timeout");
    s_now += 5000U;
    alert_service_post(ALERT_OBS_CAMERA_RECOVERED, ALERT_SRC_CAMERA, NULL, NULL);
    detect_service_camera_recovered(s_now);
    run(2000, true, 0.30f, 0.0f);
    before = s_alarms;
    for (int i = 0; i < 10; i++) {
        run(180, true, 0.46f, 0.0f);
        run(3000, true, 0.30f, 0.0f);
    }
    CHECK(s_alarms == before && s_al.phase == ALERT_PHASE_AWAKE, "a blink still ends after a camera restart");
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

/* the live numbers change nothing; every field is printed once (feature 009) */
static void test_live(void)
{
    boot();
    calibrate(0.05f, 0.90f);
    s_live = true;
    run(1000, true, 0.05f, 0.0f);
    run_at(500, 0.9f, 5.0f, 0.0f);
    run(500, false, 0.0f, 0.0f);
    CHECK(closure_alarms(1800, 0.9f, 0.0f, 0.0f), "alarms as usual while a PC watches");
    s_live = false;
}

/* feature 010: the numbers of a trip reach the recorder */
static void test_trip_record(void)
{
    boot();
    memset(s_trip_ev, 0, sizeof s_trip_ev);
    s_trip_frames = 0;
    calibrate(0.05f, 0.90f);
    CHECK(s_trip_ev[TRIP_EV_CALIB] == 1U && s_trip_a >= 559U && s_trip_a <= 561U && s_trip_d == 0U, "the calibration with its threshold");
    CHECK(s_trip_frames > 100U, "every picture");
    run(60000, true, 0.05f, 0.0f);
    s_trip_closed = s_trip_away = 0;
    run(600, true, 0.9f, 0.0f);
    CHECK(s_trip_closed == 10U && s_trip_away == 0U, "closed eyes");
    run_at(600, 0.05f, 0.0f, 1.2f);
    CHECK(s_trip_closed == 10U && s_trip_away == 10U, "away from the driving posture");
    run(600, false, 0.0f, 0.0f);
    CHECK(s_trip_closed == 10U && s_trip_away == 10U, "no face: neither");
    for (int i = 0; i < 3; i++) yawn();
    run(1000, true, 0.05f, 0.0f);
    CHECK(s_trip_ev[TRIP_EV_YAWN] == 3U && s_trip_ev[TRIP_EV_ADVICE] == 1U, "three yawns and the advice");
    run_at(35000, 0.05f, 0.0f, 0.5f);
    CHECK(s_trip_ev[TRIP_EV_POSTURE] == 1U, "a new driving posture");
    alert_service_request_calibration();
    calibrate(0.05f, 0.05f);
    CHECK(s_trip_ev[TRIP_EV_CALIB_FAIL] == 1U, "a failed calibration");
    /* D-034: the start by itself, and the threshold when it has moved */
    boot();
    memset(s_trip_ev, 0, sizeof s_trip_ev);
    run(3500, true, 0.05f, 0.0f);
    CHECK(s_trip_ev[TRIP_EV_CALIB] == 1U && s_trip_d == 3U && s_trip_a >= 560U && s_trip_a <= 580U, "started by itself: threshold 0.57");
    run(60000, true, 0.05f, 0.0f);
    CHECK(s_trip_ev[TRIP_EV_CALIB] == 1U, "nothing new, nothing written");
    run(120000, true, 0.45f, 0.0f);
    CHECK(s_trip_ev[TRIP_EV_CALIB] >= 2U && s_trip_ev[TRIP_EV_CALIB] <= 5U && s_trip_d == 4U && s_trip_a > 670U && s_trip_a < 750U,
          "open eyes read 0.45 now: 0.73, in steps of 0.05");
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
    test_start();
    test_doubt();
    const int alarms = s_alarms, cues = s_ncues;
    test_new_posture();
    test_turned_head();
    test_passenger();
    test_weak_detection();
    test_cut_closure();
    test_close_levels();
    test_button_and_faults();
    test_yawn_gaps();
    test_live();
    test_trip_record();
    test_analyzer();
    printf("DETECT_SERVICE_TESTS %s failures=%d alarms=%d cues=%d\n", s_fail ? "FAIL" : "PASS", s_fail, alarms, cues);
    return s_fail ? 1 : 0;
}
