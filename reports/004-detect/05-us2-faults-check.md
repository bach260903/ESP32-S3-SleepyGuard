# T009 check: detector and garbled-frame faults on the board (2026-12-14 21:15-21:24)

Bench builds with `CONFIG_BRINGUP_DETECT_FAULT_*` (Kconfig choice, NONE in normal firmware). The local
`sdkconfig` was switched with `build/board-run/setopt.py` and set back afterwards.

## Models not loaded (`BRINGUP_DETECT_FAULT_MODEL_INIT`, 40 s, `05-us2-model-init.log`)

| Check | Result |
| --- | --- |
| Start-up | `DETECT_READY face_model=fail eye_model=fail selftest=FAIL` at 64 ms |
| Alert | CAMERA_FAULT `DETECTOR_INIT` (cause `face_model`) at the same millisecond; fault pattern starts after 0 ms |
| Repeat | `ALERT_FAULT` every 5000 ms (gaps 5004, 5000 x6) |
| Camera | keeps running (22.2 fps, analysis 1.3 ms: only the garbled check); no eye decisions are made |
| `check_alert_log.py` | ALERT_CHECK PASS |

## Garbled frames (`BRINGUP_DETECT_FAULT_GARBLED`, 75 s, `05-us2-garbled.log`)

Frames 200-299 of every 1000 are reported garbled (person in front of the camera, eye distance about 30 px).

| Check | Result |
| --- | --- |
| Fault | after 5 garbled frames: `EYE_DECISION obs=CAMERA_FAULT` at 13716 ms, ALERT_STATE AWAKE -> CAMERA_FAULT `FRAME_GARBLED` at 13717 ms |
| Pattern start | 1 ms and 0 ms after the fault (two episodes, <= 100) |
| Repeat | `ALERT_FAULT` 5000 ms later while the frames stayed garbled |
| Recovery | 1 s of clean frames: `CAMERA_RECOVERED` at 19074 ms, CAMERA_FAULT -> AWAKE, the eye decision started afresh (CLOSED/OPEN 45 ms later) |
| Second episode | frame 1200: fault again at 71074 ms (capture ended inside it) |
| Alert loop | gap 20 ms throughout |

`check_alert_log.py` flags one 52 s "gap" between ALERT_FAULT lines: these are the two separate episodes,
not a missed repeat. `check_detect_log.py` flags 115 garbled frames: injected on purpose here.
