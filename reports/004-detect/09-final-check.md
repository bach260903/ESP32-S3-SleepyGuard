# T012 check: normal firmware, 125 s, calibration then eyes open (2026-12-15 20:59, evening, room light)

Normal build (calibration at start-up, alert service on), `09-final-125s.log`. The person calibrated, then
was asked to keep the eyes open, look at the camera and blink naturally until the end (glasses not
recorded; both earlier runs tonight were with glasses).

| Check | Result |
| --- | --- |
| Models | ready, self-test exact, 495 ms |
| Calibration | first attempt: median open 0.008, closed 0.670, threshold **0.339**; cues OPEN/CLOSE/DONE played (`ALERT_CUE ... playing`) |
| Camera (`check_final_log.py`) | FINAL_LOG PASS: 0 invalid frames, 0 warnings or errors (the ESP-DL notices are gone) |
| Frame rate with a face (`check_detect_log.py`) | min 14.7, mean 16.5 fps; face in 91% of frames; 1 frame flagged garbled, no fault |
| Alert loop (`check_alert_log.py`) | gap 21 ms, 0 dropped lines, ALERT_CHECK PASS |
| **False alarms with the eyes open (SC-004)** | **FAIL: 14 ALARM transitions in about 110 s after the calibration** |

## Why

After the calibration the face got smaller (eye distance 24.7 px during the calibration, 14-26 px after,
mean 21) and the two eyes disagreed: at the decision changes one eye often read 0.6-0.97 while the other
read 0.0-0.2. The mean p hovered at 0.37-0.54, above the 0.339 threshold, and with the 0.10 hysteresis
the state stayed CLOSED long enough for ALARM. The evening runs with glasses showed the same one-eye
pattern (lens reflections from the room light are the likely cause).

A replay of the eval runs with other eye combinations does not fix it: requiring both eyes closed (min)
loses most real closures behind glasses (the right eye never reads closed), and max behaves like the mean.

## Status of the success criteria tonight (evening, glasses)

- Met: SC-001 frame rate, SC-005/SC-007 (US1 run, D-018), SC-006 (fault builds), SC-008 calibration
  works (thresholds 0.24-0.34 on the first attempt).
- Not met in evening light with glasses: SC-002 (frame accuracy 92.6-94.9%), SC-004 (14 false alarms).
- Not yet run in the project scope (daylight, D-010): the integrated firmware with and without glasses.
