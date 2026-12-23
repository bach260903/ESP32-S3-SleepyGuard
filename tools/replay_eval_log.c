/* Feature 004, D-020: replays a recorded eval run (EVAL_FRAME lines, numbers only) through the real C code
 * of the firmware with the settings of main/bringup_config.h: eye_calib (levels and posture baseline
 * from the calibration frames), eye_auto (the threshold follows, D-034), posture_gate, eye_decision (with the
 * posture gate), alert_logic and the feature 005 drowsiness monitor (EVAL_DROWSY lines).
 * With "auto" the watch starts by itself like in the normal firmware, without looking at the calibration of the log.
 * Prints the log again with pose= on each frame after the calibration and the EVAL_EYE / EVAL_ALERT lines
 * that the eval build of today logs on the board, so tools/check_detect_log.py can score an older run as
 * the firmware of today would have run it. Bench analysis only, not part of the firmware.
 *
 * Build and run from the repository root (any C11 host compiler):
 *   gcc -std=c11 -O1 -Imain -Icomponents/alert_logic/include -Icomponents/eye_calib/include
 *       -Icomponents/eye_decision/include -Icomponents/posture_gate/include -Icomponents/drowsy_monitor/include
 *       tools/replay_eval_log.c components/alert_logic/alert_logic.c components/eye_calib/eye_calib.c
 *       components/eye_decision/eye_decision.c components/posture_gate/posture_gate.c
 *       components/eye_calib/eye_auto.c components/drowsy_monitor/drowsy_monitor.c -lm -o build/replay_eval_log
 *   build/replay_eval_log 1 auto < reports/004-detect/10-posture-2.log > build/replay.log   (1 gate on, 0 off)
 *   python tools/check_detect_log.py build/replay.log */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "alert_logic.h"
#include "bringup_config.h"
#include "drowsy_monitor.h"
#include "eye_auto.h"
#include "eye_calib.h"
#include "eye_decision.h"
#include "posture_gate.h"

static double num(const char *s, const char *key, double dflt)
{
    char k[32];
    snprintf(k, sizeof k, " %s=", key);
    const char *p = strstr(s, k);
    return p ? atof(p + strlen(k)) : dflt;
}

static void alert_line(const char *pre, const alert_state_t *al, const alert_transition_t *tr, uint64_t t)
{
    if (tr->changed) {
        printf("%s | I (0) eval: EVAL_ALERT from=%s to=%s reason=%s since=%llu t=%llu\n", pre,
               alert_phase_name(tr->from), alert_phase_name(tr->to), tr->reason ? tr->reason : "-",
               (unsigned long long)(al->closed ? al->closed_since_ms : 0U), (unsigned long long)t);
    }
}

int main(int argc, char **argv)
{
    const bool gate = argc < 2 || atoi(argv[1]) != 0, automatic = argc > 2 && strcmp(argv[2], "auto") == 0;
    const eye_calib_config_t ccfg = {CALIB_FACE_STEADY_MS, CALIB_OPEN_MS, CALIB_OPEN_SETTLE_MS, CALIB_CLOSED_MS,
                                     CALIB_CLOSED_SETTLE_MS, CALIB_MIN_OPEN_FRAMES, CALIB_MIN_CLOSED_FRAMES,
                                     CALIB_MIN_SEPARATION, CALIB_THR_MIN, CALIB_THR_MAX, EYE_CLOSED_THRESHOLD,
                                     CALIB_MAX_ATTEMPTS, CALIB_RETRY_PAUSE_MS, CALIB_GRACE_MS, CALIB_MAX_OPEN,
                                     CALIB_FALLBACK_MARGIN, CALIB_FALLBACK_MIN, CALIB_STEADY_GAP_MS, CALIB_WAIT_MS,
                                     EYE_HYSTERESIS, CALIB_AT};
    const eye_auto_config_t aucfg = {START_STEADY_MS, START_GAP_MS, START_WAIT_MS, START_SAME, START_MAX_P, LEVEL_TAU_MS,
                                     LEVEL_QUANTILE, LEVEL_CLOSED_WEIGHT, LEVEL_CLOSED, LEVEL_AT, SURE_AT, CALIB_THR_MIN,
                                     CALIB_THR_MAX, EYE_HYSTERESIS};
    eye_decision_config_t ecfg = {EYE_CLOSED_THRESHOLD, EYE_HYSTERESIS, EYE_FACE_LOST_MS, EYE_BROKEN_RUN_FAULT,
                                  EYE_BROKEN_CLEAR_MS, EYE_AWAY_CANCEL_MS, EYE_AWAY_HOLD_MS, EYE_CLOSED_THRESHOLD,
                                  SURE_MEAN_MS, DOUBT_HOLD_MS, ALERT_ALARM_MS};
    if (!gate) {
        ecfg.away_cancel_ms = 0U;
    }
    const posture_gate_config_t pcfg = {POSTURE_MAX_DY, POSTURE_MAX_DX, POSTURE_MIN_SCALE, POSTURE_MAX_SCALE,
                                        POSTURE_TIP_PITCH, POSTURE_TILT_ROLL_DEG, POSTURE_MAX_YAW};
    const posture_learn_config_t lcfg = {POSTURE_KEEP_MS, POSTURE_GAP_MS, POSTURE_SAME, POSTURE_MIN_OPEN,
                                         POSTURE_FAR_DIST, POSTURE_FAR_MS, ALERT_SUSPECT_MS};
    const alert_config_t acfg = {ALERT_SUSPECT_MS, ALERT_ALARM_MS, ALERT_FAULT_REPEAT_MS, ALERT_TICK_MS,
                                 ALERT_ALARM_MAX_MS, ALERT_FACE_LOST_ALARM_MS};
    const drowsy_config_t dcfg = {DROWSY_PERCLOS_WINDOW_S, DROWSY_MIN_COVERAGE, DROWSY_PERCLOS_L1, DROWSY_PERCLOS_L1_DELTA,
                                  DROWSY_PERCLOS_L2, DROWSY_PERCLOS_L2_DELTA, DROWSY_PERCLOS_MAX_BASE,
                                  DROWSY_LONG_CLOSURE_MS, DROWSY_LONG_WINDOW_MS, DROWSY_LONG_L1_COUNT, ALERT_ALARM_MS,
                                  DROWSY_MICRO_WINDOW_MS, DROWSY_MICRO_L2_COUNT, DROWSY_DRIVE_BREAK_MS, DROWSY_REST_MS,
                                  DROWSY_L1_REPEAT_MS, DROWSY_L2_REPEAT_MS, DROWSY_YAWN_WINDOW_MS, DROWSY_YAWN_L1_COUNT};
    if (!eye_auto_config_valid(&aucfg) || !eye_decision_config_valid(&ecfg) || !posture_gate_config_valid(&pcfg) || !posture_learn_config_valid(&lcfg) || !alert_config_valid(&acfg) ||
        !drowsy_config_valid(&dcfg)) {
        fprintf(stderr, "invalid settings in bringup_config.h\n");
        return 2;
    }
    static eye_calib_t calib;
    static eye_auto_t au;
    static posture_model_t pm;
    eye_decision_t dec;
    alert_state_t al;
    static drowsy_monitor_t dm;
    int dm_level = 0;
    bool started = false, calibrated = false;
    static char line[4096];
    while (fgets(line, sizeof line, stdin)) {
        line[strcspn(line, "\r\n")] = '\0';
        const char *f = strstr(line, "EVAL_FRAME ");
        if (f == NULL) {
            if (strstr(line, "EVAL_EYE ") == NULL && strstr(line, "EVAL_ALERT ") == NULL) {
                puts(line); /* keep everything but decisions of the recorded build */
            }
            continue;
        }
        char pre[64] = "";
        const char *bar = strstr(line, " | ");
        if (bar != NULL && bar - line < (long)sizeof pre) {
            memcpy(pre, line, (size_t)(bar - line));
            pre[bar - line] = '\0';
        }
        f -= 1; /* keys are found as " key=" */
        const uint64_t t = (uint64_t)num(f, "t", 0);
        const bool face = num(f, "face", 0) != 0, eye_ok = num(f, "eye_ok", 0) != 0, broken = num(f, "broken", 0) != 0;
        const float p = (float)num(f, "p", 0);
        const posture_t pose = {(float)num(f, "d", 0), (float)num(f, "cx", 0), (float)num(f, "cy", 0),
                                (float)num(f, "pit", 0), (float)num(f, "roll", 0), (float)num(f, "yaw", 0)};
        if (!started) {
            eye_calib_init(&calib, &ccfg, t);
            eye_auto_init(&au, &aucfg, t);
            started = true;
        }
        if (!calibrated) {
            printf("%s\n", line);
            if (face && !broken) {
                eye_calib_posture(&calib, &pose, t);
            }
            float thr = 0.0f, hyst = 0.0f;
            const posture_baseline_t *base = NULL;
            if (automatic) {
                if (face && eye_ok && !broken && eye_auto_frame(&au, &pose, p, false, t) == EYE_AUTO_START) {
                    base = &au.posture;
                    thr = au.thr;
                    hyst = au.hyst;
                }
            } else if (eye_calib_frame(&calib, eye_ok && !broken, p, t) == CALIB_EV_MONITOR) {
                base = &calib.posture;
                thr = calib.threshold;
                hyst = calib.hyst;
                if (!calib.used_default) {
                    eye_auto_measured(&au, calib.median_open, calib.median_closed, calib.posture.valid, t);
                }
            }
            if (base != NULL) {
                calibrated = true;
                printf("%s | I (0) eval: REPLAY_CALIB thr=%.3f posture_valid=%d d=%.1f pit=%.3f gate=%d at_ms=%llu\n", pre,
                       (double)thr, base->valid ? 1 : 0, (double)base->base.d, (double)base->base.pitch, gate ? 1 : 0,
                       (unsigned long long)t);
                eye_decision_init(&dec, &ecfg, t);
                (void)eye_decision_set_levels(&dec, thr, hyst, au.sure > thr ? au.sure : thr);
                posture_model_init(&pm, base);
                alert_init(&al, &acfg, t);
                drowsy_init(&dm, &dcfg, t);
            }
            continue;
        }
        posture_frame_t pf = {POSTURE_NORMAL, true, true, false};
        char pose_c = '-';
        if (face && !broken) {
            pf = posture_model_frame(&pm, &pcfg, &lcfg, &pose, eye_ok, p < eye_decision_open_below(&dec),
                                     eye_decision_closed_ms(&dec, t), t);
            pose_c = !pf.use_eyes ? 'X' : (pf.cls == POSTURE_AWAY ? 'A' : (pf.cls == POSTURE_NOD ? 'D' : 'N'));
            if (pf.learned) {
                printf("%s | I (0) eval: REPLAY_POSTURE_LEARNED n=%u t=%llu\n", pre, (unsigned)pm.learned,
                       (unsigned long long)t);
            }
        }
        if (face && eye_ok && !broken && pf.use_eyes) {
            if (eye_auto_frame(&au, &pose, p, dec.eye == EYE_STATE_CLOSED, t) == EYE_AUTO_POSTURE) {
                posture_model_init(&pm, &au.posture);
            }
            (void)eye_decision_adjust(&dec, au.thr, au.hyst, au.sure);
        }
        /* a recorded pose= (eval build with D-020) is replaced by the one of today's settings */
        char *old = strstr(line, " pose=");
        if (old != NULL) {
            *old = '\0';
        }
        printf("%s pose=%c\n", line, pose_c);
        const eye_frame_t ef = {broken, face && pf.face, eye_ok && pf.use_eyes, p, pf.cls == POSTURE_AWAY};
        const uint32_t cancels = dec.cancels, expiries = dec.away_hold_expiries;
        const eye_out_t out = eye_decision_frame(&dec, &ef, t);
        if (out != EYE_OUT_NONE) {
            printf("%s | I (0) eval: EVAL_EYE obs=%s cancel=%d expired=%d t=%llu\n", pre, eye_out_name(out),
                   dec.cancels != cancels ? 1 : 0, dec.away_hold_expiries != expiries ? 1 : 0,
                   (unsigned long long)t);
            alert_observation_t obs = {ALERT_OBS_OPEN, t, ALERT_SRC_CAMERA, NULL, NULL};
            switch (out) {
            case EYE_OUT_CLOSED: obs.kind = ALERT_OBS_CLOSED; break;
            case EYE_OUT_NO_FACE: obs.kind = ALERT_OBS_NO_FACE; break;
            case EYE_OUT_FAULT_GARBLED:
                obs.kind = ALERT_OBS_CAMERA_FAULT;
                obs.fault_code = "FRAME_GARBLED";
                obs.cause = "garbled_frames";
                break;
            case EYE_OUT_RECOVERED: obs.kind = ALERT_OBS_CAMERA_RECOVERED; break;
            default: break;
            }
            alert_transition_t tr = {0};
            if (alert_observe(&al, &obs, &tr) == ALERT_ACCEPTED) {
                alert_line(pre, &al, &tr, t);
            }
        }
        const alert_transition_t d = alert_tick(&al, t);
        alert_line(pre, &al, &d, t);
        if (out == EYE_OUT_CLOSED) {
            drowsy_eye_closed(&dm, t, dec.away_hold_expiries == expiries);
        } else if (out == EYE_OUT_OPEN || out == EYE_OUT_NO_FACE || out == EYE_OUT_FAULT_GARBLED) {
            drowsy_eye_opened(&dm, t, dec.cancels != cancels);
        } else if (dec.away_hold_expiries != expiries) {
            drowsy_eye_uncount(&dm);
        }
        drowsy_frame(&dm, t, face && pf.face, face && eye_ok && !broken && pf.cls != POSTURE_AWAY, dec.eye == EYE_STATE_CLOSED);
        const drowsy_advice_t adv = drowsy_update(&dm, t, dec.eye != EYE_STATE_CLOSED);
        if (adv.cue != DROWSY_CUE_NONE || adv.level != dm_level) {
            printf("%s | I (0) eval: EVAL_DROWSY level=%d reasons=0x%02x cue=%s perclos=%.3f base=%.3f coverage=%.2f long=%u micro=%u t=%llu\n",
                   pre, adv.level, (unsigned)adv.reasons, drowsy_cue_name(adv.cue), (double)adv.perclos,
                   (double)dm.base_perclos, (double)adv.coverage, (unsigned)adv.long_count, (unsigned)adv.micro_count,
                   (unsigned long long)t);
            dm_level = adv.level;
        }
    }
    if (calibrated) {
        printf("REPLAY_END thr=%.3f open=%.3f closed=%.3f\n", (double)dec.config.closed_thr, (double)au.level,
               (double)au.config.closed_level);
    }
    return calibrated ? 0 : 1;
}
