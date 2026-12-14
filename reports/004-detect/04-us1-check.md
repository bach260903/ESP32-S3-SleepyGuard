# T007 check: US1 with the real camera, a person in front of it (2026-12-14 21:03, evening, no glasses)

Run: normal firmware, `tools/scenarios/detect_us1.txt` (cues on the PC screen and PC beeps), 140 s,
log `04-us1-noglasses.log`. The person's own verdict afterwards: "khá đạt" (works fairly well).

## What the log proves

| Check | Result |
| --- | --- |
| Closure timing with camera inputs (`check_alert_log.py`) | SUSPECT 752-759 ms, ALARM 1502-1519 ms after the camera's CLOSED (750 / 1500 required) |
| Buzzer off after OPEN or face lost | 0 ms (all cases) |
| D-018 on the board | ALARM -> NO_FACE (silent) at 54.4 s, FACE_LOST_ALARM 5003 ms later, ended when the face came back |
| Frame rate with a face in view (`check_detect_log.py`) | min 16.9, mean 20.3 fps (>= 10) |
| Alert loop / camera | gap 21 ms, 0 dropped lines, 0 invalid frames, 14 of 1892 frames flagged by the garbled check, no FRAME_GARBLED fault |
| ALERT_CHECK | PASS (after a checker fix: a repeated NO_FACE during the face-lost pattern is not an "off" trigger) |

## What it does not prove

The person's closures did not line up with the cues (closed during the intro, open during two of the
three closure cues, face out of view 54-72 s and 88-125 s), so the cue checker cannot score caught
closures or false alarms: `DETECT_CHECK FAIL` here says nothing about accuracy. Two conditions differ
from spike 003: the face was small (eye distance 14-26 px, mostly about 20; the spike sat closer) and it
was evening light. Open eyes often gave p(closed) 0.5-0.7, close to the 0.80 threshold, so the eye state
flickered. Accuracy is measured per frame in T011 (labelled mode, board cues, closer, good light).
