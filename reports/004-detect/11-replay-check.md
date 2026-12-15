# D-020 check on the recorded posture runs (replay through the C code), 2026-12-16

No board run tonight. `tools/replay_eval_log.c` feeds the recorded numbers of `10-posture-2.log` and
`10-posture.log` (EVAL_FRAME lines, no images) through the firmware code of today: `eye_calib` (threshold and
posture baseline from the calibration frames), `posture_gate`, `eye_decision` with the posture gate and
`alert_logic`, all with the settings of `main/bringup_config.h`. `tools/check_detect_log.py` scores the output
the same way as a board run of the new eval build (which logs the same EVAL_EYE / EVAL_ALERT lines).

```
gcc -std=c11 -O1 -Imain -Icomponents/alert_logic/include -Icomponents/eye_calib/include \
    -Icomponents/eye_decision/include -Icomponents/posture_gate/include tools/replay_eval_log.c \
    components/alert_logic/alert_logic.c components/eye_calib/eye_calib.c \
    components/eye_decision/eye_decision.c components/posture_gate/posture_gate.c -lm -o build/replay_eval_log
build/replay_eval_log 1 < reports/004-detect/10-posture-2.log > build/replay.log     # 0 = gate off
python tools/check_detect_log.py build/replay.log
```

The replay reproduces the board calibration of posture run 2 (threshold 0.289 on both), posture baseline
d = 27.1 px, pitch 0.463.

## ALARM per step

ALARM transitions of the alert logic, counted at the start of the closure, 2 s reaction after each beep.

| Run | Gate | B | O | C | O | H | O | L | O | N | O | F | O | R | O |
| --- | --- | - | - | - | - | - | - | - | - | - | - | - | - | - | - |
| posture 2 | off | 1 | 2 | 1 | 1 | **1** | 0 | **1** | 0 | 1 | 0 | 0 | 1 | 1 | 0 |
| posture 2 | on | 1 | 2 | 1 | 1 | **0** | 0 | **0** | 0 | 1 | 0 | 0 | 1 | 1 | 0 |
| posture 1 | off | 0 | 0 | 0 | 0 | 0 | 1 | 2 | 0 | 0 | 0 | 2 | 0 | 0 | 0 |
| posture 1 | on | 0 | 0 | 0 | 0 | 0 | 0 | 2 | 0 | 0 | 0 | 2 | 0 | 0 | 0 |

Posture run 2, gate on: 4 closures cancelled, 2 holds ran out near the end of the 8 s phone steps without
reaching ALARM. `check_detect_log.py`: SC-009 PASS (no ALARM in H, L, F; ALARM in C and N), DETECT_CHECK PASS.
With the gate off SC-009 fails (H and L alarm). Posture run 1 is not scored: the steps were not followed.
The alarms in B and O of run 2 came from reading the step list on a screen below the camera (eyes lowered,
head still); the posture gate cannot see those (see the residual risks of D-020).

## Why these three numbers

- **Shrinking face limit 0.50** (not 0.75): during the simulated head drop some frames show the face at
  0.55x with a pitch of 0.86-1.0, so with 0.75 they read as AWAY and the simulated sleep loses its ALARM.
- **Cancel window 700 ms** (the first draft had 1300 ms): when a person looks down on purpose the eyes read
  closed 45-495 ms before the posture turns AWAY (6 cases in the two runs). A closure older than the window
  is taken as eyes that closed before the head moved, as when falling asleep, and keeps counting, so a
  shorter window protects more of those. 700 ms is above every voluntary case seen and below SUSPECT
  (750 ms), so a cancelled closure never beeps; with 1300 ms a closure could beep at 750 ms and then be
  cancelled. In the simulated sleep of run 2 the eyes closed slowly (p around the threshold from 2.8 s into
  the step, one open frame at 3.6 s) and the ALARM came from the closure that started when the head read
  as NOD (4.3 s), with either window.
- **Hold limit 5000 ms** (the first draft held back without limit): in the phone steps the eyes read closed
  for the whole look (5.6-6.1 s, not one open frame), so no "the eyes were open a moment ago" rule can tell
  a phone look from sleep. Only a time limit bounds the risk. With 5000 ms an ALARM comes at the latest
  6.5 s into a look down; 4000 ms brings back both phone alarms of the recorded run. A person who falls
  asleep while the head is already away from the posture is alarmed late, but always.

## Not covered by this data

- A forward head drop at the same moment as the eyes close (the gate then delays the ALARM by up to 5 s).
- A long look at the phone: the new posture schedule adds step P (12 s, ALARM expected); board run T022.
- Daylight, other people, a real car.
