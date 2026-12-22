/* Feature 002 host tests for components/alert_logic (T005 US1, T009 US2, T013 US3); feature 004 T004 (D-018). */
#include <stdio.h>
#include <string.h>

#include "alert_logic.h"

static int s_fail = 0;
static int s_group_fail = 0;
static const char *s_group = "";

#define CHECK(cond, msg)                                                                 \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            printf("FAIL [%s] %s (line %d)\n", s_group, msg, __LINE__);                  \
            s_fail++;                                                                    \
            s_group_fail++;                                                              \
        }                                                                                \
    } while (0)

static const alert_config_t CFG = {750U, 1500U, 5000U, 50U, 0U, 0U}; /* no alarm cap, no D-018 pattern */

static void begin(const char *group)
{
    s_group = group;
    s_group_fail = 0;
}

static void end(void)
{
    printf("%s %s\n", s_group_fail ? "GROUP_FAIL" : "GROUP_PASS", s_group);
}

static alert_result_t obs(alert_state_t *s, alert_obs_kind_t kind, uint64_t at, alert_source_t src,
                          alert_transition_t *t)
{
    alert_observation_t o = {kind, at, src, NULL, NULL};
    alert_transition_t dummy;
    return alert_observe(s, &o, t ? t : &dummy);
}

static alert_result_t fault(alert_state_t *s, uint64_t at, alert_source_t src, const char *code, const char *cause)
{
    alert_observation_t o = {ALERT_OBS_CAMERA_FAULT, at, src, code, cause};
    alert_transition_t t;
    return alert_observe(s, &o, &t);
}

/* ---------------------------------------------------------------- US1: two-level alert */
static void test_us1_thresholds(void)
{
    begin("us1_thresholds");
    CHECK(alert_config_valid(&CFG), "default config valid");
    const alert_config_t bad1 = {1500U, 1500U, 5000U, 50U, 0U, 0U};
    const alert_config_t bad2 = {750U, 1500U, 5000U, 60U, 0U, 0U};
    const alert_config_t bad3 = {0U, 1500U, 5000U, 50U, 0U, 0U};
    CHECK(!alert_config_valid(&bad1), "suspect must be below alarm");
    CHECK(!alert_config_valid(&bad2), "tick at most 50 ms");
    CHECK(!alert_config_valid(&bad3), "suspect positive");

    alert_state_t s;
    alert_init(&s, &CFG, 0);
    CHECK(s.phase == ALERT_PHASE_AWAKE, "starts AWAKE");
    CHECK(obs(&s, ALERT_OBS_CLOSED, 1000, ALERT_SRC_MOCK_SERIAL, NULL) == ALERT_ACCEPTED, "CLOSED accepted");
    CHECK(s.closed && s.closed_since_ms == 1000, "closure starts at the event time");
    alert_transition_t t = alert_tick(&s, 1749);
    CHECK(!t.changed && s.phase == ALERT_PHASE_AWAKE, "749 ms: still AWAKE");
    t = alert_tick(&s, 1750);
    CHECK(t.changed && t.from == ALERT_PHASE_AWAKE && t.to == ALERT_PHASE_SUSPECT, "750 ms: SUSPECT");
    t = alert_tick(&s, 2499);
    CHECK(!t.changed && s.phase == ALERT_PHASE_SUSPECT, "1499 ms: still SUSPECT");
    t = alert_tick(&s, 2500);
    CHECK(t.changed && t.to == ALERT_PHASE_ALARM, "1500 ms: ALARM");
    end();
}

static void test_us1_episode_and_open(void)
{
    begin("us1_episode_open");
    alert_state_t s;
    alert_init(&s, &CFG, 0);
    obs(&s, ALERT_OBS_CLOSED, 100, ALERT_SRC_MOCK_SERIAL, NULL);
    obs(&s, ALERT_OBS_CLOSED, 600, ALERT_SRC_MOCK_SERIAL, NULL);
    CHECK(s.closed_since_ms == 100, "repeated CLOSED keeps the original start");
    alert_tick(&s, 850);
    CHECK(s.phase == ALERT_PHASE_SUSPECT, "SUSPECT from the first CLOSED");
    alert_transition_t t;
    obs(&s, ALERT_OBS_OPEN, 900, ALERT_SRC_MOCK_SERIAL, &t);
    CHECK(t.changed && t.to == ALERT_PHASE_AWAKE && !s.closed, "OPEN -> AWAKE, closure cleared");
    alert_pattern_t p = alert_pattern(&s, 900);
    CHECK(!p.buzzer_on, "buzzer off right after OPEN");
    alert_tick(&s, 5000);
    CHECK(s.phase == ALERT_PHASE_AWAKE, "no alert after OPEN");
    /* OPEN exactly at the suspect deadline wins (same timestamp, event first) */
    obs(&s, ALERT_OBS_CLOSED, 10000, ALERT_SRC_MOCK_SERIAL, NULL);
    obs(&s, ALERT_OBS_OPEN, 10750, ALERT_SRC_MOCK_SERIAL, &t);
    CHECK(s.phase == ALERT_PHASE_AWAKE, "OPEN at 750 ms beats SUSPECT");
    alert_tick(&s, 10750);
    CHECK(s.phase == ALERT_PHASE_AWAKE, "and no SUSPECT afterwards");
    /* a CLOSED that arrives late still uses its own timestamp for the deadline */
    obs(&s, ALERT_OBS_CLOSED, 20000, ALERT_SRC_MOCK_SERIAL, NULL);
    CHECK(obs(&s, ALERT_OBS_CLOSED, 21600, ALERT_SRC_MOCK_SERIAL, &t) == ALERT_ACCEPTED, "late CLOSED accepted");
    CHECK(s.phase == ALERT_PHASE_ALARM, "deadline evaluated at the event time (1600 ms closed)");
    end();
}

static void test_us1_ack(void)
{
    begin("us1_ack");
    alert_state_t s;
    alert_init(&s, &CFG, 0);
    obs(&s, ALERT_OBS_CLOSED, 0, ALERT_SRC_MOCK_SERIAL, NULL);
    alert_tick(&s, 800);
    CHECK(alert_pattern(&s, 800).buzzer_on, "SUSPECT starts with a beep");
    alert_transition_t t;
    CHECK(obs(&s, ALERT_OBS_ACK, 820, ALERT_SRC_BUTTON, &t) == ALERT_ACCEPTED, "ACK accepted");
    CHECK(!t.changed && s.phase == ALERT_PHASE_SUSPECT && s.muted_episode, "ACK mutes, phase stays");
    CHECK(!alert_pattern(&s, 820).buzzer_on, "buzzer off after ACK");
    alert_tick(&s, 1600);
    CHECK(s.phase == ALERT_PHASE_ALARM, "still escalates to ALARM");
    for (uint64_t now = 1600; now < 4000; now += 10) {
        if (alert_pattern(&s, now).buzzer_on) {
            CHECK(0, "no beep again in the same closure after ACK");
            break;
        }
    }
    CHECK(alert_pattern(&s, 1600).led_on || alert_pattern(&s, 1800).led_on, "LED still flashes in ALARM");
    obs(&s, ALERT_OBS_OPEN, 4000, ALERT_SRC_MOCK_SERIAL, NULL);
    CHECK(!s.muted_episode, "OPEN resets the ACK latch");
    obs(&s, ALERT_OBS_CLOSED, 5000, ALERT_SRC_MOCK_SERIAL, NULL);
    alert_tick(&s, 5750);
    CHECK(s.phase == ALERT_PHASE_SUSPECT && alert_pattern(&s, 5750).buzzer_on, "new episode beeps again");
    /* ACK while AWAKE does nothing */
    alert_init(&s, &CFG, 0);
    CHECK(obs(&s, ALERT_OBS_ACK, 10, ALERT_SRC_MOCK_SERIAL, &t) == ALERT_ACCEPTED && !t.changed && !s.muted_episode,
          "ACK while AWAKE has no effect");
    end();
}

static void test_us1_time(void)
{
    begin("us1_time");
    alert_state_t s;
    alert_init(&s, &CFG, 1000);
    obs(&s, ALERT_OBS_CLOSED, 2000, ALERT_SRC_MOCK_SERIAL, NULL);
    alert_transition_t t;
    CHECK(obs(&s, ALERT_OBS_OPEN, 1500, ALERT_SRC_MOCK_SERIAL, &t) == ALERT_REJECTED_TIME, "backward event rejected");
    CHECK(s.closed && s.closed_since_ms == 2000, "rejected event changes nothing");
    t = alert_tick(&s, 1900);
    CHECK(!t.changed && s.phase == ALERT_PHASE_AWAKE, "backward tick changes nothing");
    t = alert_tick(&s, 2749);
    CHECK(s.phase == ALERT_PHASE_AWAKE, "threshold not shortened by the backward tick");
    t = alert_tick(&s, 2750);
    CHECK(s.phase == ALERT_PHASE_SUSPECT, "SUSPECT exactly at 750 ms");
    alert_observation_t o = {(alert_obs_kind_t)99, 3000, ALERT_SRC_MOCK_SERIAL, NULL, NULL};
    CHECK(alert_observe(&s, &o, &t) == ALERT_REJECTED_INVALID && s.phase == ALERT_PHASE_SUSPECT,
          "unknown kind rejected without change");
    end();
}

static void test_us1_patterns(void)
{
    begin("us1_patterns");
    alert_state_t s;
    alert_init(&s, &CFG, 0);
    CHECK(alert_pattern(&s, 0).led_on && !alert_pattern(&s, 0).buzzer_on, "AWAKE: LED steady on, quiet");
    CHECK(alert_pattern(&s, 777).led_on, "AWAKE LED steady");
    obs(&s, ALERT_OBS_CLOSED, 0, ALERT_SRC_MOCK_SERIAL, NULL);
    alert_tick(&s, 750); /* SUSPECT entered at 750: 100 ms on every 1000 ms */
    CHECK(alert_pattern(&s, 750).buzzer_on && alert_pattern(&s, 849).buzzer_on, "SUSPECT on 0-99 ms");
    CHECK(!alert_pattern(&s, 850).buzzer_on && !alert_pattern(&s, 1749).buzzer_on, "SUSPECT off 100-999 ms");
    alert_tick(&s, 1500); /* ALARM entered at 1500: 200 on / 200 off */
    CHECK(alert_pattern(&s, 1500).buzzer_on && alert_pattern(&s, 1699).buzzer_on, "ALARM on 0-199");
    CHECK(!alert_pattern(&s, 1700).buzzer_on && !alert_pattern(&s, 1899).buzzer_on, "ALARM off 200-399");
    CHECK(alert_pattern(&s, 1900).buzzer_on, "ALARM on again at 400");
    int edges_suspect = 0, edges_alarm = 0;
    for (uint64_t now = 1500; now < 3500; now++) {
        if (alert_pattern(&s, now).buzzer_on != alert_pattern(&s, now + 1).buzzer_on) edges_alarm++;
    }
    alert_init(&s, &CFG, 0);
    obs(&s, ALERT_OBS_CLOSED, 0, ALERT_SRC_MOCK_SERIAL, NULL);
    alert_tick(&s, 750);
    for (uint64_t now = 750; now < 1499; now++) {
        if (alert_pattern(&s, now).buzzer_on != alert_pattern(&s, now + 1).buzzer_on) edges_suspect++;
    }
    CHECK(edges_alarm > 2 * edges_suspect, "ALARM is denser than SUSPECT");
    for (uint64_t now = 0; now < 4000; now += 7) {
        const alert_pattern_t p = alert_pattern(&s, now);
        if (p.next_due_ms <= now || p.next_due_ms > now + CFG.tick_ms) {
            CHECK(0, "next_due within (now, now + tick_ms]");
            break;
        }
    }
    end();
}

/* ---------------------------------------------------------------- US2: camera fault */
static void test_us2_fault(void)
{
    begin("us2_fault");
    alert_state_t s;
    alert_init(&s, &CFG, 0);
    obs(&s, ALERT_OBS_CLOSED, 0, ALERT_SRC_MOCK_SERIAL, NULL);
    alert_tick(&s, 1600);
    CHECK(s.phase == ALERT_PHASE_ALARM, "precondition ALARM");
    CHECK(fault(&s, 1700, ALERT_SRC_CAMERA, "FRAME_TIMEOUT", "frame_timeout") == ALERT_ACCEPTED, "fault accepted");
    CHECK(s.phase == ALERT_PHASE_CAMERA_FAULT && !s.closed, "fault wins and clears the closure");
    CHECK(s.fault_code && strcmp(s.fault_code, "FRAME_TIMEOUT") == 0, "fault code kept");
    CHECK(s.last_cause && strcmp(s.last_cause, "frame_timeout") == 0, "cause kept");
    /* three 100 ms pulses at the start of each 5 s period */
    CHECK(alert_pattern(&s, 1700).buzzer_on && !alert_pattern(&s, 1800).buzzer_on, "pulse 1 then gap");
    CHECK(alert_pattern(&s, 1900).buzzer_on && alert_pattern(&s, 2100).buzzer_on, "pulses 2 and 3");
    CHECK(!alert_pattern(&s, 2200).buzzer_on && !alert_pattern(&s, 6699).buzzer_on, "quiet until 5 s");
    CHECK(alert_pattern(&s, 6700).buzzer_on && alert_pattern(&s, 11700).buzzer_on, "repeats every 5 s");
    CHECK(alert_pattern(&s, 61700).buzzer_on, "keeps repeating while the fault lasts");
    /* eye events cannot create a drowsiness alarm or clear the fault */
    alert_transition_t t;
    obs(&s, ALERT_OBS_CLOSED, 2000, ALERT_SRC_MOCK_SERIAL, &t);
    alert_tick(&s, 5000);
    CHECK(s.phase == ALERT_PHASE_CAMERA_FAULT && !s.closed, "CLOSED during fault ignored");
    obs(&s, ALERT_OBS_OPEN, 5100, ALERT_SRC_MOCK_SERIAL, &t);
    CHECK(s.phase == ALERT_PHASE_CAMERA_FAULT, "OPEN cannot clear the fault");
    /* ACK silences the buzzer only */
    obs(&s, ALERT_OBS_ACK, 5200, ALERT_SRC_BUTTON, &t);
    CHECK(s.muted_episode && !alert_pattern(&s, 6700).buzzer_on, "ACK: buzzer quiet");
    CHECK(alert_pattern(&s, 6700).led_on, "ACK: LED pattern continues");
    /* cause update during the same fault keeps the mute */
    fault(&s, 9000, ALERT_SRC_CAMERA, "CAMERA_RECOVERING", "frame_timeout");
    CHECK(s.muted_episode && strcmp(s.fault_code, "CAMERA_RECOVERING") == 0, "same episode: code updated, still muted");
    /* D-028: but "the camera will not come back by itself" is news and must be heard once more */
    fault(&s, 9020, ALERT_SRC_CAMERA, "RECOVERY_EXHAUSTED", "budget_empty");
    CHECK(!s.muted_episode && s.phase == ALERT_PHASE_CAMERA_FAULT && alert_pattern(&s, 11700).buzzer_on,
          "permanent fault after a silenced short one: audible again");
    obs(&s, ALERT_OBS_ACK, 9040, ALERT_SRC_BUTTON, &t);
    fault(&s, 9060, ALERT_SRC_CAMERA, "RECOVERY_EXHAUSTED", "budget_empty");
    CHECK(s.muted_episode && !alert_pattern(&s, 11700).buzzer_on, "silenced itself, reported again: stays quiet");
    fault(&s, 9080, ALERT_SRC_CAMERA, "WORKER_STOP_TIMEOUT", "stop");
    CHECK(!s.muted_episode, "the other permanent fault is news too");
    /* recovery: mock cannot clear a real fault, camera can */
    CHECK(obs(&s, ALERT_OBS_CAMERA_RECOVERED, 9100, ALERT_SRC_MOCK_SERIAL, &t) == ALERT_REJECTED_SOURCE,
          "mock RECOVERED rejected for a real fault");
    CHECK(obs(&s, ALERT_OBS_CAMERA_RECOVERED, 9200, ALERT_SRC_CAMERA, &t) == ALERT_ACCEPTED, "camera RECOVERED");
    CHECK(s.phase == ALERT_PHASE_AWAKE && !s.closed && !s.muted_episode && s.fault_code == NULL, "back to AWAKE, clean");
    obs(&s, ALERT_OBS_CLOSED, 9300, ALERT_SRC_MOCK_SERIAL, NULL);
    alert_tick(&s, 10049);
    CHECK(s.phase == ALERT_PHASE_AWAKE, "no stale closure after recovery");
    CHECK(obs(&s, ALERT_OBS_CAMERA_RECOVERED, 10100, ALERT_SRC_CAMERA, &t) == ALERT_REJECTED_STATE,
          "RECOVERED without a fault rejected");
    /* a bench (mock) fault can be cleared by a mock RECOVERED */
    fault(&s, 11000, ALERT_SRC_MOCK_SERIAL, "MOCK_FAULT", "bench");
    CHECK(obs(&s, ALERT_OBS_CAMERA_RECOVERED, 11100, ALERT_SRC_MOCK_SERIAL, &t) == ALERT_ACCEPTED &&
              s.phase == ALERT_PHASE_AWAKE,
          "mock fault cleared by mock RECOVERED");
    CHECK(fault(&s, 12000, ALERT_SRC_CAMERA, NULL, "x") == ALERT_REJECTED_INVALID, "fault needs a code");
    /* a new fault episode after ACK beeps again */
    fault(&s, 13000, ALERT_SRC_CAMERA, "FRAME_TIMEOUT", "frame_timeout");
    CHECK(!s.muted_episode && alert_pattern(&s, 13000).buzzer_on, "new fault episode is audible");
    end();
}

/* ---------------------------------------------------------------- US3: no face, input checks */
static void test_us3_no_face(void)
{
    begin("us3_no_face");
    alert_state_t s;
    alert_init(&s, &CFG, 0);
    obs(&s, ALERT_OBS_CLOSED, 0, ALERT_SRC_MOCK_SERIAL, NULL);
    alert_tick(&s, 1000);
    CHECK(s.phase == ALERT_PHASE_SUSPECT, "precondition SUSPECT");
    alert_transition_t t;
    obs(&s, ALERT_OBS_NO_FACE, 1100, ALERT_SRC_MOCK_SERIAL, &t);
    CHECK(t.changed && s.phase == ALERT_PHASE_NO_FACE && !s.closed, "NO_FACE: own phase, closure cleared");
    CHECK(!alert_pattern(&s, 1100).buzzer_on, "NO_FACE is quiet");
    alert_tick(&s, 5000);
    CHECK(s.phase == ALERT_PHASE_NO_FACE, "NO_FACE is not treated as closed");
    obs(&s, ALERT_OBS_CLOSED, 6000, ALERT_SRC_MOCK_SERIAL, &t);
    CHECK(s.phase == ALERT_PHASE_AWAKE && s.closed && s.closed_since_ms == 6000, "CLOSED after NO_FACE starts new");
    alert_tick(&s, 6749);
    CHECK(s.phase == ALERT_PHASE_AWAKE, "counted from the new CLOSED");
    alert_tick(&s, 6750);
    CHECK(s.phase == ALERT_PHASE_SUSPECT, "SUSPECT 750 ms after the new CLOSED");
    /* LED patterns of the five phases are pairwise different over 5 s */
    alert_state_t ph[5];
    for (int i = 0; i < 5; i++) alert_init(&ph[i], &CFG, 0);
    obs(&ph[1], ALERT_OBS_CLOSED, 0, ALERT_SRC_MOCK_SERIAL, NULL);
    alert_tick(&ph[1], 750);
    obs(&ph[2], ALERT_OBS_CLOSED, 0, ALERT_SRC_MOCK_SERIAL, NULL);
    alert_tick(&ph[2], 1500);
    fault(&ph[3], 1500, ALERT_SRC_CAMERA, "FRAME_TIMEOUT", "frame_timeout");
    obs(&ph[4], ALERT_OBS_NO_FACE, 1500, ALERT_SRC_MOCK_SERIAL, NULL);
    CHECK(ph[0].phase == ALERT_PHASE_AWAKE && ph[1].phase == ALERT_PHASE_SUSPECT && ph[2].phase == ALERT_PHASE_ALARM &&
              ph[3].phase == ALERT_PHASE_CAMERA_FAULT && ph[4].phase == ALERT_PHASE_NO_FACE,
          "five phases prepared");
    int on[5] = {0}, edges[5] = {0};
    for (int i = 0; i < 5; i++) {
        bool prev = alert_pattern(&ph[i], 1500).led_on;
        for (uint64_t now = 1500; now < 6500; now++) {
            const bool cur = alert_pattern(&ph[i], now).led_on;
            on[i] += cur;
            edges[i] += cur != prev;
            prev = cur;
        }
    }
    for (int i = 0; i < 5; i++) {
        for (int j = i + 1; j < 5; j++) {
            if (on[i] == on[j] && edges[i] == edges[j]) {
                printf("  LED pattern %d and %d look the same (on=%d edges=%d)\n", i, j, on[i], edges[i]);
                CHECK(0, "LED patterns must differ between phases");
            }
        }
    }
    end();
}

/* ---------------------------------------------------------------- alarm sounds at most alarm_max_ms */
static void test_alarm_max(void)
{
    begin("alarm_max_1min");
    const alert_config_t cfg = {750U, 1500U, 5000U, 50U, 60000U, 0U};
    CHECK(alert_config_valid(&cfg), "config with a 60 s cap is valid");
    alert_state_t s;
    alert_init(&s, &cfg, 0);
    obs(&s, ALERT_OBS_CLOSED, 0, ALERT_SRC_MOCK_SERIAL, NULL);
    alert_tick(&s, 1500);
    CHECK(s.phase == ALERT_PHASE_ALARM, "ALARM at 1.5 s");
    bool sounded_late = false;
    for (uint64_t now = 1500; now < 61500; now += 10) {
        alert_tick(&s, now);
        sounded_late |= alert_pattern(&s, now).buzzer_on && now >= 61000;
    }
    CHECK(sounded_late && !s.alarm_timed_out, "still sounding in the last half second before the cap");
    alert_tick(&s, 61500); /* 60 s after ALARM started */
    CHECK(s.phase == ALERT_PHASE_ALARM && s.alarm_timed_out, "after 60 s: still ALARM, timed out");
    bool any_beep = false, any_led = false;
    for (uint64_t now = 61500; now < 120000; now += 10) {
        alert_tick(&s, now);
        any_beep |= alert_pattern(&s, now).buzzer_on;
        any_led |= alert_pattern(&s, now).led_on;
    }
    CHECK(!any_beep, "buzzer stays off after the 1 minute cap");
    CHECK(any_led, "LED keeps flashing the ALARM pattern");
    alert_transition_t t;
    obs(&s, ALERT_OBS_OPEN, 120000, ALERT_SRC_MOCK_SERIAL, &t);
    CHECK(t.changed && t.to == ALERT_PHASE_AWAKE && !s.alarm_timed_out, "waking up turns it off and resets");
    obs(&s, ALERT_OBS_CLOSED, 121000, ALERT_SRC_MOCK_SERIAL, NULL);
    alert_tick(&s, 122500);
    CHECK(s.phase == ALERT_PHASE_ALARM && alert_pattern(&s, 122500).buzzer_on, "a new closure sounds again");
    /* cap 0 = no limit (previous behaviour) */
    alert_init(&s, &CFG, 0);
    obs(&s, ALERT_OBS_CLOSED, 0, ALERT_SRC_MOCK_SERIAL, NULL);
    alert_tick(&s, 1500);
    alert_tick(&s, 100000);
    bool beeps_late = false;
    for (uint64_t now = 99000; now < 100000; now += 10) beeps_late |= alert_pattern(&s, now).buzzer_on;
    CHECK(!s.alarm_timed_out && beeps_late, "no cap configured: still sounding after 98 s");
    end();
}

/* ---------------------------------------------------------------- D-018: face lost after a closure alert */
static uint64_t first_edge(alert_state_t *s, uint64_t from, uint64_t to, bool buzzer, bool level)
{
    for (uint64_t now = from; now < to; now++) {
        const alert_pattern_t p = alert_pattern(s, now);
        if ((buzzer ? p.buzzer_on : p.led_on) == level) return now;
    }
    return UINT64_MAX;
}

static void closed_to(alert_state_t *s, uint64_t at, alert_phase_t want)
{
    obs(s, ALERT_OBS_CLOSED, at, ALERT_SRC_CAMERA, NULL);
    alert_tick(s, at + (want == ALERT_PHASE_ALARM ? 1500U : 750U));
}

static void test_d018_face_lost(void)
{
    begin("d018_face_lost");
    const alert_config_t cfg = {750U, 1500U, 5000U, 20U, 60000U, 5000U};
    CHECK(alert_config_valid(&cfg), "config with face_lost_alarm_ms is valid");
    CHECK(strcmp(alert_phase_name(ALERT_PHASE_FACE_LOST_ALARM), "FACE_LOST_ALARM") == 0, "phase name");
    alert_state_t s;
    alert_transition_t t;

    /* ALARM, then the face leaves the frame: quiet NO_FACE, after 5 s the distinct pattern */
    alert_init(&s, &cfg, 0);
    closed_to(&s, 0, ALERT_PHASE_ALARM);
    CHECK(s.phase == ALERT_PHASE_ALARM, "precondition ALARM");
    obs(&s, ALERT_OBS_NO_FACE, 2000, ALERT_SRC_CAMERA, &t);
    CHECK(t.changed && s.phase == ALERT_PHASE_NO_FACE && s.lost_during_alert, "ALARM -> NO_FACE, flag set");
    bool quiet = true;
    for (uint64_t now = 2000; now < 7000; now += 5) {
        alert_tick(&s, now);
        quiet &= !alert_pattern(&s, now).buzzer_on;
    }
    CHECK(quiet && s.phase == ALERT_PHASE_NO_FACE, "silent for the first 5 s of the loss");
    t = alert_tick(&s, 7000);
    CHECK(t.changed && t.to == ALERT_PHASE_FACE_LOST_ALARM && strcmp(t.reason, "face_lost_after_closed") == 0,
          "5 s after the loss: FACE_LOST_ALARM");
    /* D-023: one group of 2 long beeps, again 15 s later, then quiet (a driver who left the seat) */
    CHECK(alert_pattern(&s, 7000).buzzer_on && alert_pattern(&s, 7399).buzzer_on, "beep 1: 400 ms");
    CHECK(!alert_pattern(&s, 7400).buzzer_on && !alert_pattern(&s, 7599).buzzer_on, "200 ms pause");
    CHECK(alert_pattern(&s, 7600).buzzer_on && alert_pattern(&s, 7999).buzzer_on && alert_pattern(&s, 7999).led_on,
          "beep 2, LED with it");
    CHECK(!alert_pattern(&s, 8000).buzzer_on, "the group ends at 1 s");
    CHECK(alert_pattern(&s, 8000).next_due_ms <= 7000 + 15000, "the next group is an output edge");
    CHECK(first_edge(&s, 8000, 22000, true, true) == UINT64_MAX, "quiet until 15 s");
    CHECK(first_edge(&s, 8000, 10000, false, true) != UINT64_MAX, "the LED flashes slowly in between");
    obs(&s, ALERT_OBS_NO_FACE, 9000, ALERT_SRC_CAMERA, &t);
    CHECK(!t.changed && s.phase == ALERT_PHASE_FACE_LOST_ALARM, "a repeated NO_FACE keeps the pattern");
    CHECK(alert_pattern(&s, 22000).buzzer_on && alert_pattern(&s, 22600).buzzer_on && !alert_pattern(&s, 23000).buzzer_on,
          "second group at 15 s");
    for (uint64_t now = 9000; now < 67000; now += 10) alert_tick(&s, now);
    CHECK(first_edge(&s, 23000, 90000, true, true) == UINT64_MAX, "then no beep at all");
    CHECK(first_edge(&s, 67000, 69000, false, true) != UINT64_MAX, "LED keeps flashing");
    /* the face comes back with eyes open: everything stops */
    obs(&s, ALERT_OBS_OPEN, 90000, ALERT_SRC_CAMERA, &t);
    CHECK(t.changed && t.to == ALERT_PHASE_AWAKE && !s.lost_during_alert && !s.alarm_timed_out, "OPEN ends it");

    /* from SUSPECT too; the face back with eyes closed starts a new closure counted from that event */
    alert_init(&s, &cfg, 0);
    closed_to(&s, 0, ALERT_PHASE_SUSPECT);
    CHECK(s.phase == ALERT_PHASE_SUSPECT, "precondition SUSPECT");
    obs(&s, ALERT_OBS_NO_FACE, 800, ALERT_SRC_CAMERA, NULL);
    alert_tick(&s, 5800);
    CHECK(s.phase == ALERT_PHASE_FACE_LOST_ALARM, "SUSPECT -> NO_FACE -> FACE_LOST_ALARM at 5 s");
    obs(&s, ALERT_OBS_CLOSED, 6000, ALERT_SRC_CAMERA, &t);
    CHECK(t.changed && s.phase == ALERT_PHASE_AWAKE && s.closed && s.closed_since_ms == 6000 && !s.lost_during_alert,
          "CLOSED after the pattern: new closure from this event");
    alert_tick(&s, 7500);
    CHECK(s.phase == ALERT_PHASE_ALARM && alert_pattern(&s, 7500).buzzer_on, "then the normal ALARM at 1.5 s");

    /* the face lost while the eyes were open: quiet NO_FACE only (US3 unchanged) */
    alert_init(&s, &cfg, 0);
    obs(&s, ALERT_OBS_OPEN, 0, ALERT_SRC_CAMERA, NULL);
    obs(&s, ALERT_OBS_NO_FACE, 100, ALERT_SRC_CAMERA, NULL);
    alert_tick(&s, 20000);
    CHECK(s.phase == ALERT_PHASE_NO_FACE && !s.lost_during_alert && first_edge(&s, 20000, 25000, true, true) == UINT64_MAX,
          "loss with eyes open: no pattern");
    /* a short closure (AWAKE, under 750 ms) before the loss does not count */
    alert_init(&s, &cfg, 0);
    obs(&s, ALERT_OBS_CLOSED, 0, ALERT_SRC_CAMERA, NULL);
    obs(&s, ALERT_OBS_NO_FACE, 500, ALERT_SRC_CAMERA, NULL);
    alert_tick(&s, 10000);
    CHECK(s.phase == ALERT_PHASE_NO_FACE, "loss during a closure under 750 ms: no pattern");
    /* the face returns before 5 s, then is lost again with eyes open: no pattern */
    alert_init(&s, &cfg, 0);
    closed_to(&s, 0, ALERT_PHASE_ALARM);
    obs(&s, ALERT_OBS_NO_FACE, 2000, ALERT_SRC_CAMERA, NULL);
    obs(&s, ALERT_OBS_OPEN, 4000, ALERT_SRC_CAMERA, NULL);
    obs(&s, ALERT_OBS_NO_FACE, 4500, ALERT_SRC_CAMERA, NULL);
    alert_tick(&s, 12000);
    CHECK(s.phase == ALERT_PHASE_NO_FACE && !s.lost_during_alert, "face back open before 5 s clears the flag");

    /* the ALARM already used its minute: losing the face does not start another one (1-minute cap) */
    alert_init(&s, &cfg, 0);
    closed_to(&s, 0, ALERT_PHASE_ALARM);
    alert_tick(&s, 61500);
    CHECK(s.alarm_timed_out, "precondition: ALARM timed out");
    obs(&s, ALERT_OBS_NO_FACE, 62000, ALERT_SRC_CAMERA, NULL);
    alert_tick(&s, 70000);
    CHECK(s.phase == ALERT_PHASE_NO_FACE && first_edge(&s, 70000, 75000, true, true) == UINT64_MAX,
          "no second minute after a timed-out ALARM");

    /* ACK mutes the pattern (LED keeps going); a camera fault takes over and clears it */
    alert_init(&s, &cfg, 0);
    closed_to(&s, 0, ALERT_PHASE_ALARM);
    obs(&s, ALERT_OBS_NO_FACE, 2000, ALERT_SRC_CAMERA, NULL);
    alert_tick(&s, 7000);
    obs(&s, ALERT_OBS_ACK, 7100, ALERT_SRC_MOCK_SERIAL, NULL);
    CHECK(s.muted_episode && first_edge(&s, 7100, 9000, true, true) == UINT64_MAX &&
              first_edge(&s, 7100, 9000, false, true) != UINT64_MAX,
          "ACK silences the pattern, LED keeps flashing");
    fault(&s, 9000, ALERT_SRC_CAMERA, "FRAME_GARBLED", "garbled_run");
    CHECK(s.phase == ALERT_PHASE_CAMERA_FAULT && !s.lost_during_alert, "camera fault takes over");
    obs(&s, ALERT_OBS_CAMERA_RECOVERED, 10000, ALERT_SRC_CAMERA, NULL);
    alert_tick(&s, 20000);
    CHECK(s.phase == ALERT_PHASE_AWAKE, "after recovery: AWAKE, no pattern");

    /* face_lost_alarm_ms = 0 turns D-018 off */
    const alert_config_t off = {750U, 1500U, 5000U, 20U, 60000U, 0U};
    alert_init(&s, &off, 0);
    closed_to(&s, 0, ALERT_PHASE_ALARM);
    obs(&s, ALERT_OBS_NO_FACE, 2000, ALERT_SRC_CAMERA, NULL);
    alert_tick(&s, 30000);
    CHECK(s.phase == ALERT_PHASE_NO_FACE, "face_lost_alarm_ms 0: quiet NO_FACE only");

    /* the pattern differs from the ALARM and the fault pattern (buzzer, over 5 s) */
    alert_state_t ph[3];
    for (int i = 0; i < 3; i++) alert_init(&ph[i], &cfg, 0);
    closed_to(&ph[0], 0, ALERT_PHASE_ALARM);
    fault(&ph[1], 1500, ALERT_SRC_CAMERA, "FRAME_TIMEOUT", "frame_timeout");
    closed_to(&ph[2], 0, ALERT_PHASE_ALARM);
    obs(&ph[2], ALERT_OBS_NO_FACE, 1500, ALERT_SRC_CAMERA, NULL);
    alert_tick(&ph[2], 6500);
    int on[3] = {0}, edges[3] = {0};
    for (int i = 0; i < 3; i++) {
        const uint64_t start = i == 2 ? 6500U : 1500U;
        bool prev = alert_pattern(&ph[i], start).buzzer_on;
        for (uint64_t now = start; now < start + 5000U; now++) {
            const bool cur = alert_pattern(&ph[i], now).buzzer_on;
            on[i] += cur;
            edges[i] += cur != prev;
            prev = cur;
        }
    }
    CHECK(edges[2] != edges[0] && edges[2] != edges[1] && on[2] != on[1], "buzzer pattern is distinct");
    end();
}

/* ---------------------------------------------------------------- D-019: calibration cues */
static int cue_beeps(alert_cue_t cue, uint32_t *total_ms, uint32_t *longest_on)
{
    int beeps = 0;
    bool prev = false, on = false;
    uint32_t run = 0, edge = 0;
    *longest_on = 0;
    uint64_t t = 0;
    for (; t < 5000U; t++) {
        if (!alert_cue_level(cue, t, &on, &edge)) break;
        if (on && !prev) beeps++;
        run = on ? run + 1U : 0U;
        if (run > *longest_on) *longest_on = run;
        prev = on;
    }
    *total_ms = (uint32_t)t;
    return beeps;
}

static void test_d019_cues(void)
{
    begin("d019_cues");
    uint32_t total = 0, longest = 0;
    /* D-023: the number of beeps is the step; one long beep = start again */
    CHECK(cue_beeps(ALERT_CUE_OPEN, &total, &longest) == 1 && longest == 300U && total == 300U, "OPEN (step 1): 1 beep");
    CHECK(cue_beeps(ALERT_CUE_CLOSE, &total, &longest) == 2 && longest == 200U && total == 600U, "CLOSE (step 2): 2 beeps");
    CHECK(cue_beeps(ALERT_CUE_DONE, &total, &longest) == 3 && longest == 200U && total == 1000U, "DONE (step 3): 3 beeps");
    CHECK(cue_beeps(ALERT_CUE_FAIL, &total, &longest) == 1 && longest == 1000U && total == 1000U, "FAIL: one long 1 s beep");
    bool on = true;
    uint32_t edge = 0;
    CHECK(!alert_cue_level(ALERT_CUE_NONE, 0, &on, &edge), "NONE plays nothing");
    CHECK(!alert_cue_level((alert_cue_t)42, 0, &on, &edge), "unknown cue plays nothing");
    CHECK(alert_cue_level(ALERT_CUE_CLOSE, 150, &on, &edge) && on && edge == 50U, "edge: 50 ms to the end of beep 1");
    CHECK(alert_cue_level(ALERT_CUE_CLOSE, 300, &on, &edge) && !on && edge == 100U, "edge: 100 ms to beep 2");
    CHECK(strcmp(alert_cue_name(ALERT_CUE_DONE), "DONE") == 0, "cue name");
    end();
}

/* ---------------------------------------------------------------- D-021: break advice cues, harder alarm */
static void test_d021(void)
{
    begin("d021_rest_cues_and_escalation");
    uint32_t total = 0, longest = 0;
    /* D-023: advice is short beeps in repeated groups: 2 x "beep-beep" (level 1), 3 x "beep-beep-beep-beep" (level 2) */
    CHECK(cue_beeps(ALERT_CUE_REST1, &total, &longest) == 4 && longest == 120U && total == 1220U,
          "REST1: 2 groups of 2 short beeps");
    CHECK(cue_beeps(ALERT_CUE_REST2, &total, &longest) == 12 && longest == 100U && total == 2900U,
          "REST2: 3 groups of 4 short beeps");
    bool lon = true;
    uint32_t ledge = 0;
    CHECK(alert_cue_level(ALERT_CUE_REST1, 360, &lon, &ledge) && !lon && ledge == 500U, "REST1: 500 ms pause between groups");
    CHECK(alert_cue_level(ALERT_CUE_REST1, 860, &lon, &ledge) && lon && ledge == 120U, "REST1: second group starts at 860 ms");
    CHECK(strcmp(alert_cue_name(ALERT_CUE_REST1), "REST1") == 0 && strcmp(alert_cue_name(ALERT_CUE_REST2), "REST2") == 0,
          "rest cue names");
    /* ALARM: 200/200 for 3 s, then 400 on / 100 off */
    alert_state_t s;
    alert_init(&s, &CFG, 0);
    obs(&s, ALERT_OBS_CLOSED, 0, ALERT_SRC_MOCK_SERIAL, NULL);
    alert_tick(&s, 1500); /* ALARM entered at 1500 */
    CHECK(alert_pattern(&s, 1500 + 2400).buzzer_on && !alert_pattern(&s, 1500 + 2700).buzzer_on &&
              alert_pattern(&s, 1500 + 2999).buzzer_on,
          "first 3 s: still 200/200 (on 2400-2599, off 2600-2799, on 2800-2999)");
    CHECK(alert_pattern(&s, 1500 + 3000).buzzer_on && alert_pattern(&s, 1500 + 3399).buzzer_on, "after 3 s: on 0-399");
    CHECK(!alert_pattern(&s, 1500 + 3400).buzzer_on && !alert_pattern(&s, 1500 + 3499).buzzer_on, "then off 400-499");
    CHECK(alert_pattern(&s, 1500 + 3500).buzzer_on, "on again at 500");
    const alert_pattern_t p = alert_pattern(&s, 1500 + 2900);
    CHECK(p.next_due_ms <= 1500 + 3000, "the switch at 3 s is an output edge");
    const alert_pattern_t q = alert_pattern(&s, 1500 + 3450);
    CHECK(q.next_due_ms == 1500 + 3500, "next edge in the hard pattern");
    int on_ms = 0;
    for (uint64_t t = 1500 + 3000; t < 1500 + 8000; t++) on_ms += alert_pattern(&s, t).buzzer_on ? 1 : 0;
    CHECK(on_ms == 4000, "hard pattern: 80% on");
    alert_tick(&s, 1500 + 9000);
    obs(&s, ALERT_OBS_ACK, 1500 + 9000, ALERT_SRC_BUTTON, NULL);
    CHECK(!alert_pattern(&s, 1500 + 9100).buzzer_on && alert_pattern(&s, 1500 + 9100).led_on, "ACK still mutes it");
    end();
}

int main(void)
{
    test_d021();
    test_d019_cues();
    test_d018_face_lost();
    test_alarm_max();
    test_us1_thresholds();
    test_us1_episode_and_open();
    test_us1_ack();
    test_us1_time();
    test_us1_patterns();
    test_us2_fault();
    test_us3_no_face();
    printf("ALERT_LOGIC_TESTS %s failures=%d\n", s_fail ? "FAIL" : "PASS", s_fail);
    return s_fail ? 1 : 0;
}
