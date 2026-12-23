/* Feature 002 alert service: alert task (state machine + outputs), logger task, bench input task.
 * Feature 004 adds the D-019 calibration cues and the CALIBRATE bench command.
 * Serial contract: specs/002-buzzer-state-controller/contracts/serial.md. */
#include "alert_service.h"

#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>

#include "alert_output.h"
#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "bringup_config.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "sdkconfig.h"
#include "trip_service.h"

static const char *TAG = "alert";

typedef struct {
    alert_obs_kind_t kind;
    alert_source_t source;
    const char *code;
    const char *cause;
    alert_cue_t cue; /* not NONE: a calibration cue request (D-019), not an observation */
} alert_item_t;

typedef struct {
    char text[112];
} log_line_t;

static QueueHandle_t s_obs_q;
static QueueHandle_t s_log_q;
static atomic_uint s_valid_frames;
static atomic_uint s_dropped_obs;
static atomic_uint s_dropped_logs;
static atomic_bool s_calibrate_req;
static atomic_int s_phase;        /* alert_phase_t, written by the alert task */
static atomic_uint s_live_until;  /* feature 009: seconds since boot */

static uint64_t now_ms(void)
{
    return (uint64_t)(esp_timer_get_time() / 1000);
}

/* ---------------------------------------------------------------- logger: never blocks the caller */
static void alog(const char *fmt, ...)
{
    log_line_t line;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line.text, sizeof(line.text), fmt, ap);
    va_end(ap);
    if (s_log_q == NULL || xQueueSend(s_log_q, &line, 0) != pdTRUE) {
        atomic_fetch_add(&s_dropped_logs, 1U);
    }
}

static void logger_task(void *arg)
{
    (void)arg;
    log_line_t line;
    unsigned reported_drops = 0;
    for (;;) {
        if (xQueueReceive(s_log_q, &line, portMAX_DELAY) == pdTRUE) {
            ESP_LOGI(TAG, "%s", line.text);
        }
        const unsigned drops = atomic_load(&s_dropped_logs) + atomic_load(&s_dropped_obs);
        if (drops != reported_drops) {
            ESP_LOGW(TAG, "ALERT_DROPPED logs=%u observations=%u", atomic_load(&s_dropped_logs),
                     atomic_load(&s_dropped_obs));
            reported_drops = drops;
        }
    }
}

/* ---------------------------------------------------------------- alert task */
static void alert_task(void *arg)
{
    (void)arg;
    const alert_config_t cfg = {ALERT_SUSPECT_MS, ALERT_ALARM_MS, ALERT_FAULT_REPEAT_MS, ALERT_TICK_MS,
                                ALERT_ALARM_MAX_MS, ALERT_FACE_LOST_ALARM_MS};
    alert_state_t st;
    alert_init(&st, &cfg, now_ms());
    if (!alert_config_valid(&cfg)) {
        alog("ALERT_CONFIG invalid suspect_ms=%u alarm_ms=%u tick_ms=%u", (unsigned)cfg.suspect_ms,
             (unsigned)cfg.alarm_ms, (unsigned)cfg.tick_ms);
    }
    const esp_err_t out_err = alert_output_init();
    alog("ALERT_READY suspect_ms=%u alarm_ms=%u alarm_max_ms=%u fault_repeat_ms=%u tick_ms=%u output=%s",
         (unsigned)cfg.suspect_ms, (unsigned)cfg.alarm_ms, (unsigned)cfg.alarm_max_ms, (unsigned)cfg.fault_repeat_ms,
         (unsigned)cfg.tick_ms, out_err == ESP_OK ? "ok" : esp_err_to_name(out_err));
    alog("ALERT_READY_D018 face_lost_alarm_ms=%u", (unsigned)cfg.face_lost_alarm_ms);
#if CONFIG_BRINGUP_SILENT_BENCH
    alog("ALERT_SILENT_BENCH the speaker is off in this build, never drive with it");
#endif

    uint64_t health_last = now_ms(), loop_prev = health_last;
    unsigned loops = 0, max_gap = 0;
    bool out_buzzer = false, out_led = false, out_known = false;
    uint64_t last_fault_log = 0;
    bool fault_log_now = false;
    bool timeout_logged = false;
    unsigned frames_at_fault = 0;
    alert_cue_t cue = ALERT_CUE_NONE; /* D-019 calibration cue being played */
    uint64_t cue_start = 0;
    for (;;) {
        uint64_t now = now_ms();
        /* health: the loop must keep running even when the console is not read (FR-011) */
        loops++;
        if (now - loop_prev > max_gap) {
            max_gap = (unsigned)(now - loop_prev);
        }
        loop_prev = now;
        if (now - health_last >= ALERT_HEALTH_PERIOD_MS) {
            alog("ALERT_HEALTH loops=%u max_loop_gap_ms=%u dropped_logs=%u dropped_obs=%u at_ms=%llu", loops, max_gap,
                 atomic_load(&s_dropped_logs), atomic_load(&s_dropped_obs), (unsigned long long)now);
            loops = 0;
            max_gap = 0;
            health_last = now;
        }
        alert_pattern_t p = alert_pattern(&st, now);
        if (cue != ALERT_CUE_NONE) {
            /* a calibration cue only plays while nothing else needs the speaker */
            bool cue_on = false;
            uint32_t cue_edge = 0;
            if ((st.phase == ALERT_PHASE_AWAKE || st.phase == ALERT_PHASE_NO_FACE) &&
                alert_cue_level(cue, now - cue_start, &cue_on, &cue_edge)) {
                p.buzzer_on = cue_on;
                p.led_on = cue_on;
                const uint64_t due = now + (cue_edge ? cue_edge : 1U);
                if (due < p.next_due_ms) {
                    p.next_due_ms = due;
                }
            } else {
                cue = ALERT_CUE_NONE;
            }
        }
        if (!out_known || p.buzzer_on != out_buzzer || p.led_on != out_led) {
            alert_output_set(p.buzzer_on, p.led_on);
            out_buzzer = p.buzzer_on;
            out_led = p.led_on;
            out_known = true;
            alog("ALERT_OUTPUT phase=%s buzzer=%d led=%d muted=%d at_ms=%llu cue=%s", alert_phase_name(st.phase),
                 p.buzzer_on ? 1 : 0, p.led_on ? 1 : 0, st.muted_episode ? 1 : 0, (unsigned long long)now,
                 alert_cue_name(cue));
        }
        if (st.phase == ALERT_PHASE_CAMERA_FAULT && (fault_log_now || now - last_fault_log >= cfg.fault_repeat_ms)) {
            fault_log_now = false;
            alog("ALERT_FAULT code=%s last_cause=%s at_ms=%llu", st.fault_code ? st.fault_code : "unknown",
                 st.last_cause ? st.last_cause : "unknown", (unsigned long long)now);
            last_fault_log = now;
        }
        const uint64_t wait = p.next_due_ms > now ? p.next_due_ms - now : 1U;
        alert_item_t item;
        const TickType_t wait_ticks = pdMS_TO_TICKS(wait) > 0 ? pdMS_TO_TICKS(wait) : 1;
        const bool got = xQueueReceive(s_obs_q, &item, wait_ticks) == pdTRUE;
        if (got && item.cue != ALERT_CUE_NONE) {
            /* D-019 calibration cue: played only while nothing else needs the speaker */
            now = now_ms();
            const bool can_play = st.phase == ALERT_PHASE_AWAKE || st.phase == ALERT_PHASE_NO_FACE;
            if (can_play) {
                cue = item.cue;
                cue_start = now;
            }
            alog("ALERT_CUE cue=%s result=%s phase=%s at_ms=%llu", alert_cue_name(item.cue),
                 can_play ? "playing" : "skipped", alert_phase_name(st.phase), (unsigned long long)now);
        } else if (got) {
            now = now_ms();
            const alert_observation_t obs = {item.kind, now, item.source, item.code, item.cause};
            alert_transition_t t = {false, st.phase, st.phase, "none"};
            alert_result_t res;
            if (item.kind == ALERT_OBS_CAMERA_RECOVERED && item.source == ALERT_SRC_MOCK_SERIAL &&
                st.phase == ALERT_PHASE_CAMERA_FAULT && atomic_load(&s_valid_frames) == frames_at_fault) {
                res = ALERT_REJECTED_STATE; /* contract: only after a valid camera frame has arrived */
                alog("MOCK_INPUT result=rejected reason=no_valid_frame kind=%s at_ms=%llu", alert_obs_name(item.kind),
                     (unsigned long long)now);
            } else {
                res = alert_observe(&st, &obs, &t);
                if (item.source != ALERT_SRC_MOCK_SERIAL) {
                    /* camera (feature 004) and button inputs: the time the logic used, for the checker */
                    alog("ALERT_OBS result=%s kind=%s source=%s at_ms=%llu",
                         res == ALERT_ACCEPTED ? "accepted" : alert_result_name(res), alert_obs_name(item.kind),
                         alert_source_name(item.source), (unsigned long long)now);
                } else {
                    if (res == ALERT_ACCEPTED) {
                        alog("MOCK_INPUT result=accepted kind=%s at_ms=%llu", alert_obs_name(item.kind),
                             (unsigned long long)now);
                    } else {
                        alog("MOCK_INPUT result=rejected reason=%s kind=%s at_ms=%llu", alert_result_name(res),
                             alert_obs_name(item.kind), (unsigned long long)now);
                    }
                }
            }
            if (t.changed) {
                alog("ALERT_STATE from=%s to=%s reason=%s at_ms=%llu source=%s", alert_phase_name(t.from),
                     alert_phase_name(t.to), t.reason, (unsigned long long)now, alert_source_name(item.source));
                trip_service_event(TRIP_EV_STATE, (uint32_t)t.from, (uint32_t)t.to, 0U, 0U);
                if (t.to == ALERT_PHASE_CAMERA_FAULT) {
                    frames_at_fault = atomic_load(&s_valid_frames);
                    fault_log_now = true; /* log the fault line right away */
                }
            } else if (res == ALERT_ACCEPTED && item.kind == ALERT_OBS_CAMERA_FAULT) {
                alog("ALERT_FAULT_UPDATE code=%s last_cause=%s at_ms=%llu", st.fault_code, st.last_cause,
                     (unsigned long long)now);
            }
        }
        const uint64_t tnow = now_ms();
        const alert_transition_t d = alert_tick(&st, tnow);
        if (d.changed) {
            alog("ALERT_STATE from=%s to=%s reason=%s at_ms=%llu source=TIMER", alert_phase_name(d.from),
                 alert_phase_name(d.to), d.reason, (unsigned long long)tnow);
            trip_service_event(TRIP_EV_STATE, (uint32_t)d.from, (uint32_t)d.to, 0U, 0U);
        }
        if (st.alarm_timed_out && !timeout_logged) {
            alog("ALERT_ALARM_TIMEOUT sounded_ms=%llu at_ms=%llu (buzzer stops, LED keeps flashing)",
                 (unsigned long long)(tnow - st.entered_ms), (unsigned long long)tnow);
        }
        timeout_logged = st.alarm_timed_out;
        atomic_store(&s_phase, (int)st.phase);
    }
}

/* ---------------------------------------------------------------- bench input (mock commands) */
#if CONFIG_BRINGUP_ALERT_MOCK_INPUT
static void handle_command(const char *cmd)
{
    static const struct {
        const char *text;
        alert_obs_kind_t kind;
    } table[] = {
        {"EYE OPEN", ALERT_OBS_OPEN},           {"EYE CLOSED", ALERT_OBS_CLOSED},
        {"FACE LOST", ALERT_OBS_NO_FACE},       {"ALERT ACK", ALERT_OBS_ACK},
        {"CAMERA FAULT", ALERT_OBS_CAMERA_FAULT}, {"CAMERA RECOVERED", ALERT_OBS_CAMERA_RECOVERED},
    };
    if (strcmp(cmd, "CALIBRATE") == 0) {
        /* D-019 bench command: the detect service restarts the eye calibration */
        alert_service_request_calibration();
        alog("MOCK_INPUT result=accepted kind=CALIBRATE at_ms=%llu", (unsigned long long)now_ms());
        return;
    }
    if (strcmp(cmd, "LIVE ON") == 0 || strcmp(cmd, "LIVE OFF") == 0) {
        /* feature 009: tools/xem_truc_tiep.html asks again every 20 s; no answer line, the numbers are the answer */
        atomic_store(&s_live_until, cmd[6] == 'N' ? (unsigned)(now_ms() / 1000U) + LIVE_LEASE_S : 0U);
        return;
    }
    if (trip_service_command(cmd)) {
        return; /* feature 010: the trip task answers */
    }
    if (strncmp(cmd, "CUE ", 4) == 0) {
        /* D-023 bench command: play one cue by name (OPEN, CLOSE, DONE, FAIL, REST1, REST2) to hear it */
        for (int c = ALERT_CUE_OPEN; c <= ALERT_CUE_REST2; c++) {
            if (strcmp(cmd + 4, alert_cue_name((alert_cue_t)c)) == 0) {
                alert_service_cue((alert_cue_t)c);
                alog("MOCK_INPUT result=accepted kind=CUE cue=%s at_ms=%llu", cmd + 4, (unsigned long long)now_ms());
                return;
            }
        }
    }
    for (size_t i = 0; i < sizeof(table) / sizeof(table[0]); i++) {
        if (strcmp(cmd, table[i].text) == 0) {
            if (table[i].kind == ALERT_OBS_CAMERA_FAULT) {
                alert_service_post(table[i].kind, ALERT_SRC_MOCK_SERIAL, "MOCK_FAULT", "bench_command");
            } else {
                alert_service_post(table[i].kind, ALERT_SRC_MOCK_SERIAL, NULL, NULL);
            }
            return;
        }
    }
    alog("MOCK_INPUT result=rejected reason=unknown_command");
}

static void input_task(void *arg)
{
    (void)arg;
    char line[48];
    size_t len = 0;
    bool overflow = false;
    for (;;) {
        char buf[32];
        /* the USB Serial/JTAG driver (installed in alert_service_start) buffers host input */
        const int n = usb_serial_jtag_read_bytes(buf, sizeof(buf), pdMS_TO_TICKS(ALERT_INPUT_POLL_MS));
        if (n <= 0) {
            continue;
        }
        for (int i = 0; i < n; i++) {
            const char c = buf[i];
            if (c == '\r') {
                continue;
            }
            if (c == '\n') {
                line[len] = '\0';
                if (overflow) {
                    alog("MOCK_INPUT result=rejected reason=too_long");
                } else if (len > 0) {
                    handle_command(line);
                }
                len = 0;
                overflow = false;
            } else if (len + 1 < sizeof(line)) {
                line[len++] = c;
            } else {
                overflow = true;
            }
        }
    }
}
#endif

/* ---------------------------------------------------------------- public */
void alert_service_post(alert_obs_kind_t kind, alert_source_t source, const char *code, const char *cause)
{
    const alert_item_t item = {kind, source, code, cause, ALERT_CUE_NONE};
    if (s_obs_q == NULL || xQueueSend(s_obs_q, &item, 0) != pdTRUE) {
        atomic_fetch_add(&s_dropped_obs, 1U);
    }
}

void alert_service_cue(alert_cue_t cue)
{
    if (cue == ALERT_CUE_NONE) {
        return;
    }
    const alert_item_t item = {ALERT_OBS_OPEN, ALERT_SRC_CAMERA, NULL, NULL, cue};
    if (s_obs_q == NULL || xQueueSend(s_obs_q, &item, 0) != pdTRUE) {
        atomic_fetch_add(&s_dropped_obs, 1U);
    }
}

void alert_service_request_calibration(void)
{
    atomic_store(&s_calibrate_req, true);
}

bool alert_service_take_calibrate_request(void)
{
    return atomic_exchange(&s_calibrate_req, false);
}

bool alert_service_live(void)
{
    return (unsigned)(now_ms() / 1000U) < atomic_load(&s_live_until);
}

alert_phase_t alert_service_phase(void)
{
    return (alert_phase_t)atomic_load(&s_phase);
}

void alert_service_note_valid_frame(void)
{
    atomic_fetch_add(&s_valid_frames, 1U);
}

void alert_service_start(void)
{
    s_obs_q = xQueueCreate(ALERT_QUEUE_DEPTH, sizeof(alert_item_t));
    s_log_q = xQueueCreate(ALERT_LOG_QUEUE_DEPTH, sizeof(log_line_t));
    if (s_obs_q == NULL || s_log_q == NULL) {
        ESP_LOGE(TAG, "ALERT_START failed queues");
        return;
    }
#if CONFIG_BRINGUP_ALERT_MOCK_INPUT
    /* console input needs the USB Serial/JTAG driver; the console then writes through it as well */
    usb_serial_jtag_driver_config_t usj = USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    if (usb_serial_jtag_driver_install(&usj) == ESP_OK) {
        usb_serial_jtag_vfs_use_driver();
    } else {
        ESP_LOGE(TAG, "ALERT_INPUT usb_serial_jtag driver install failed");
    }
#endif
    xTaskCreate(logger_task, "alert_log", ALERT_LOG_TASK_STACK_BYTES, NULL, ALERT_LOG_TASK_PRIORITY, NULL);
    xTaskCreate(alert_task, "alert", ALERT_TASK_STACK_BYTES, NULL, ALERT_TASK_PRIORITY, NULL);
#if CONFIG_BRINGUP_ALERT_MOCK_INPUT
    xTaskCreate(input_task, "alert_in", ALERT_INPUT_TASK_STACK_BYTES, NULL, ALERT_INPUT_TASK_PRIORITY, NULL);
#endif
}
