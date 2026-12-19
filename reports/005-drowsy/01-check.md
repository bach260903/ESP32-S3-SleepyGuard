# Feature 005 check (D-021), 2026-12-19

## 1. Both eyes closed vs mean of both eyes (T002)

Balanced accuracy on the labelled runs of feature 004 (`EVAL_FRAME` pl/pr), at the threshold a calibration
would give (midpoint of the open and closed medians) and at the best threshold:

```
== 06-eval-noglasses: O=853 C=437
  mean         medO=0.00 medC=1.00  at midpoint 0.50: bal=76.9% (open ok 69.9%, closed ok 84.0%)  best 79.7% at 0.95
  min(both)    medO=0.00 medC=1.00  at midpoint 0.50: bal=77.8% (open ok 78.0%, closed ok 77.6%)  best 80.6% at 0.95
  max(either)  medO=0.00 medC=1.00  at midpoint 0.50: bal=77.6% (open ok 62.4%, closed ok 92.9%)  best 78.0% at 0.90
== 06-eval-glasses: O=858 C=433
  mean         medO=0.00 medC=0.42  at midpoint 0.21: bal=95.5% (open ok 97.0%, closed ok 94.0%)  best 97.7% at 0.10
  min(both)    medO=0.00 medC=0.27  at midpoint 0.14: bal=88.4% (open ok 98.5%, closed ok 78.3%)  best 96.4% at 0.06
  max(either)  medO=0.01 medC=0.56  at midpoint 0.28: bal=95.2% (open ok 96.6%, closed ok 93.8%)  best 97.6% at 0.22
== 08-calib-eval-noglasses: O=861 C=437
  mean         medO=0.00 medC=0.35  at midpoint 0.18: bal=88.8% (open ok 94.8%, closed ok 82.8%)  best 89.5% at 0.15
  min(both)    medO=0.00 medC=0.15  at midpoint 0.07: bal=86.3% (open ok 95.2%, closed ok 77.3%)  best 88.0% at 0.06
  max(either)  medO=0.01 medC=0.50  at midpoint 0.25: bal=88.5% (open ok 94.1%, closed ok 82.8%)  best 89.8% at 0.14
== 08-calib-eval-glasses: O=843 C=427
  mean         medO=0.01 medC=0.53  at midpoint 0.27: bal=90.5% (open ok 83.9%, closed ok 97.2%)  best 91.3% at 0.17
  min(both)    medO=0.00 medC=0.44  at midpoint 0.22: bal=85.3% (open ok 89.3%, closed ok 81.3%)  best 91.4% at 0.07
  max(either)  medO=0.01 medC=0.68  at midpoint 0.35: bal=90.8% (open ok 83.3%, closed ok 98.4%)  best 91.2% at 0.26
```

The "both eyes closed" rule (min of the two) loses closed frames at the calibrated threshold (77-81 % against
83-97 %) and is never clearly better at its best threshold. Decision: keep the mean (06-eval-noglasses was the run
where the cues were not yet understood).

## 2. Host tests (T003, T004)

- `test_drowsy_monitor.c`: red against an empty stub (42 failures), green with `components/drowsy_monitor`, also
  under ASan/UBSan (gcc 13.3.0); gcc 11.4 on the PC: PASS. Outputs: `02-drowsy-red.txt`, `02-drowsy-green.txt`.
- `test_alert_logic.c` group d021: red against the feature 004 `alert_logic.c` (7 failures), green with the
  REST1/REST2 cues and the harder alarm after 3 s; all older groups still pass. Outputs: `02-alert-red.txt`,
  `02-alert-green.txt`.
- All host tests on the PC (gcc 11.4): PASS.

## 3. Replay of recorded runs through the C code (SC-003)

`tools/replay_eval_log.c` now also runs the drowsiness monitor. In all four recorded labelled runs the person
closed the eyes on purpose for 4-6 s; the first such closure gives level 1 (REST1), the second level 2 (REST2), as
designed. PERCLOS is not available in these runs (about 90 s, the window needs 180 s):

```
10-posture-2:
   level=1 reasons=0x08 cue=L1 perclos=-1.000 base=0.000 coverage=0.03 long=2 micro=1 t=27828
   level=2 reasons=0x18 cue=L2 perclos=-1.000 base=0.000 coverage=0.04 long=2 micro=2 t=30980
10-posture:
   level=1 reasons=0x08 cue=L1 perclos=-1.000 base=0.000 coverage=0.22 long=0 micro=1 t=75327
   level=2 reasons=0x18 cue=L2 perclos=-1.000 base=0.000 coverage=0.24 long=0 micro=2 t=79334
08-calib-eval-noglasses:
   level=1 reasons=0x08 cue=L1 perclos=-1.000 base=0.000 coverage=0.17 long=1 micro=1 t=40794
   level=2 reasons=0x18 cue=L2 perclos=-1.000 base=0.000 coverage=0.24 long=1 micro=2 t=53941
08-calib-eval-glasses:
   level=1 reasons=0x08 cue=L1 perclos=-1.000 base=0.000 coverage=0.05 long=0 micro=1 t=25486
   level=2 reasons=0x18 cue=L2 perclos=-1.000 base=0.000 coverage=0.07 long=0 micro=2 t=29629
```

## 4. Builds and board smoke run (T006)

- Eval build (POSTURE schedule) and normal build: 0 warnings, 0 errors (`01-build-eval-build.txt`,
  `02-smoke-normal-build.txt`).
- Normal firmware flashed and logged 60 s (`02-smoke-normal.log`), nobody following the cues: boot OK, no error
  or panic, 13-17 fps, `ALERT_HEALTH` max loop gap 21 ms (limit 60 ms), calibration failed twice on separation (no
  one closed the eyes on cue), so monitoring and the drowsiness monitor did not start. A run with a person is T008.

## 5. Independent review (T007)

A separate review agent read the safety logic and fuzzed it. Findings and what was done:

| # | Finding | Fix |
| - | ------- | --- |
| 1 high | The D-020 hold ran out only on an away frame with a readable closed reading: readings in the hysteresis band, unreadable eyes or short face gaps kept it from running out, so an alarm could be suppressed for minutes | The hold now runs out on any frame (also eyes unreadable, band readings, posture flicker, face gaps shorter than 2 s); only an open reading ends it |
| 2 high | NO_FACE cleared the hold: 4.9 s closed-looking away, 2.1 s without a face, repeated, never alarmed | The hold survives NO_FACE; it is forgotten only after 60 s without a face |
| 3 medium | Break cues were used up while the alert was in SUSPECT/ALARM (the cue is skipped there) | `drowsy_update(..., can_cue)`: a due cue waits until the eyes are not closed |
| 4 medium | The PERCLOS baseline could come from a late, drowsy window and switch PERCLOS off | Baseline only within the first 15 min; without it the absolute thresholds apply |
| 5 medium-low | A closure kept by the hold on a posture flicker still counted as a microsleep; a blink that ended on an away frame was booked as a cancel | `drowsy_eye_uncount`; an open reading on an away frame is now a plain OPEN |
| 6 low | A camera restart left a closure open in the drowsiness monitor | The restart ends it without counting |
| 7 low | A clock that went backwards could repeat a cue | Guarded |
| 8 low | With an invalid calibration config the drowsiness monitor never started | Started in that branch too |

After the fixes the reviewer's own probes all alarm, and a 200 000-run fuzz (random posture flicker,
unreadable eyes, face gaps under 2 s) gives a worst time from the first readable closed frame to ALARM of
6534 ms, with no run that never alarms (bound: 5 s hold + 1.5 s). Outputs: `03-eye-gate-red.txt` (8 failures
against commit ed2f48c), `03-eye-gate-green.txt`. The replay of posture run 2 still passes SC-009 (phone steps
0 ALARM, closed upright and simulated sleep ALARM).

## 6. After the review fixes

- Eval build (`04-build-eval-build.txt`) and normal build (`05-smoke-normal-build.txt`): 0 warnings, 0 errors.
- Normal firmware flashed and logged 60 s (`05-smoke-normal.log`): no error or panic; calibration failed 3 times on
  separation (nobody closed the eyes on cue), so the default threshold 0.80 was used and monitoring started with
  `drowsy=on`; `DROWSY_STATE` every 5 s, level 0; 10.9-18.3 fps; `ALERT_HEALTH` max loop gap 21 ms.
- All host tests on the PC (gcc 11.4): PASS.
