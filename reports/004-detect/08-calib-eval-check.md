# T017/T018 check: labelled eval runs with the D-019 calibration (2026-12-15 20:43-20:49, evening, room light)

Build: `CONFIG_BRINGUP_DETECT_EVAL=y`. The board calibrates first (1 long beep: eyes open 5 s, 2 beeps:
closed, 3 beeps: done), then plays 6 x (8 s open, 5 s closed). Both runs were made **with glasses**: the
person forgot to take them off for the second one. Logs `08-calib-eval-glasses.log`,
`08-calib-eval-noglasses.log` (the file name of the second run is wrong; it is a glasses run).

## Calibration

| Run | Attempts | Median open | Median closed | Threshold |
| --- | --- | --- | --- | --- |
| Glasses 1 | 1 | 0.018 | 0.545 | **0.282** |
| Glasses 2 | 1 | 0.016 | 0.464 | **0.240** |

Both took the first attempt (57/75 open frames, 32/31 closed frames).

## Accuracy

| Run | Frame balanced accuracy, calibrated | Same, fixed 0.80 | Best threshold |
| --- | --- | --- | --- |
| Glasses 1, whole run | 90.4% | 53.6% | 91.3% at 0.18 |
| Glasses 1, from 28 s (first open segment left out, see below) | 94.9% | 54.2% | 95.9% at 0.18 |
| Glasses 2, whole run | 86.0% | 50.0% | 89.4% at 0.16 |
| Glasses 2, from 27 s (first closed segment left out, see below) | 92.6% | 50.0% | 96.5% at 0.10 |

Alarm-level replay (eye decision with hysteresis 0.10, ALARM after 1.5 s continuous closure):

| Run | Threshold | Closures reaching ALARM | ALARM inside open segments (after 2 s) |
| --- | --- | --- | --- |
| Glasses 1 | 0.282 | 6 / 6 | first and last segment (p 0.44-0.85 for seconds) |
| Glasses 1 | 0.80 | 1 / 6 | 0 |
| Glasses 2 | 0.240 | 5 / 6 (first cue: eyes not closed, p 0.06) | 0 |
| Glasses 2 | 0.80 | 0 / 6 | 0 |
| No glasses (06, before D-019) | 0.80 | 5 / 6 | early segments, cues not yet understood |

## Reading

- With glasses in evening light, the calibration turns the alarm from almost never (0-1 of 6 closures
  at 0.80) into every closure the person actually made. The open segments with eyes really open gave
  no false alarm.
- Frame accuracy is just under the 95% of SC-002 (94.9%, 92.6%) and below the best threshold of each run
  (0.10-0.18): the midpoint of the medians sits high when closed eyes behind glasses spread over 0.1-0.6.
  A lower point (for example open + 1/3 of the gap) gave 95.8% / 96.1% in a replay of these two runs,
  but it lowers the daylight threshold too (spike: open eyes up to 0.44). Two evening runs of one person
  are too few to retune; the formula stays as decided in D-019.
- Labels follow the cue times, so a person's late or missed reaction counts as model error.
- No glasses with calibration was not run; replay of the earlier no-glasses run gives a threshold of 0.50
  and 98.1%.
