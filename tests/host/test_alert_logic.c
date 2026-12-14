/* Feature 002 host tests for components/alert_logic (T005 US1, T009 US2, T013 US3). */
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

static const alert_config_t CFG = {750U, 1500U, 5000U, 50U, 0U}; /* no alarm cap */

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
    const alert_config_t bad1 = {1500U, 1500U, 5000U, 50U, 0U};
    const alert_config_t bad2 = {750U, 1500U, 5000U, 60U, 0U};
    const alert_config_t bad3 = {0U, 1500U, 5000U, 50U, 0U};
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
    fault(&s, 9000, ALERT_SRC_CAMERA, "RECOVERY_EXHAUSTED", "budget_empty");
    CHECK(s.muted_episode && strcmp(s.fault_code, "RECOVERY_EXHAUSTED") == 0, "same episode: code updated, still muted");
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
    const alert_config_t cfg = {750U, 1500U, 5000U, 50U, 60000U};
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

int main(void)
{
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
