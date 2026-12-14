# T005/T006 smoke check: face + eye analysis in the camera worker (2026-12-14 20:57)

Normal build (alert service on), 125 s capture, no cue script: whoever sat in front of the camera was
not following instructions, so this run only proves the pipeline runs on the main firmware. The alarm
behaviour is judged in T007 with cues.

| Check | Result |
| --- | --- |
| Build | PASS; app 0x268850 bytes (2.4 MB, 60% of the 6 MB partition free); one unused-variable warning, fixed after this run |
| Models (`DETECT_READY`) | face ok, eye ok, CNN self-test PASS (4 vectors, error 0.000, 5.4-5.6 ms per eye), load 509 ms |
| Heap | after models: internal 219 KB, PSRAM 6.7 MB free; after camera init: internal 160 KB, PSRAM 6.4 MB |
| Frame rate (`tools/check_detect_log.py`) | with a face in view: min 14.7, mean 17.4 fps (>= 10); analysis 38 ms mean, 197 ms max (full detection) |
| Face in view | 93.5% of 2012 analysed frames, eye distance 17-39 px |
| Garbled-frame check | 4 single frames flagged (2 at start-up), no run of 5, no FRAME_GARBLED fault; FRAME_REPORT invalid = 0 |
| Alert (`tools/check_alert_log.py`) | ALERT_CHECK PASS: alert loop gap 21 ms, 0 dropped lines; camera inputs arrive as `ALERT_OBS` |
| Console warnings | 10 ESP-DL notices at model load (model copied to PSRAM, `minimize()`), so `check_final_log.py` counts warnings and fails; these two tags are set to error level after this run |

Open point: 8 ALARM transitions in 125 s with eyes that flipped between open and closed (often one eye
0.9+ and the other below 0.5). Unknown whether the person was looking at the camera; T007 answers it.
