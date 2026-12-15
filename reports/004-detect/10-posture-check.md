# Posture run 1 (D-020 data), 2026-12-15 23:30, evening

Build: `CONFIG_BRINGUP_DETECT_EVAL_POSTURE`. Log `10-posture.log`, numbers only.

- **Calibration:** the first attempt failed on separation (median open 0.030, median closed 0.006: the eyes were not closed). The second attempt succeeded: threshold 0.320, median open 0.001, median closed 0.639.
- **Posture baseline** (eyes open during the calibration): eye distance 31.0 px, eye midpoint (168, 72), pitch 0.532.

| Step | Face % | Mean p | Face size vs baseline | dy / d0 | Pitch vs baseline |
| --- | --- | --- | --- | --- | --- |
| 2 closed, upright | 74 | 0.00 | 1.04 | 0.00 | 0.94 |
| 4 phone at the chest | 84 | 0.00 | 0.97 | 0.02 | 0.94 |
| 6 phone in the lap | 96 | 0.67 | 0.91 | -0.03 | 1.06 |
| 8 simulated sleep, head dropping | 97 | 0.04 | 0.97 | 0.00 | 1.04 |
| 10 lean forward | 96 | 0.29 | 0.94 | 0.03 | 1.00 |
| 12 lean back | 91 | 0.01 | 0.97 | 0.02 | 1.04 |

## Reading

Per second, the face kept the same size (27-33 px), the same place (cx 153-172, cy 69-77) and the same pitch (0.47-0.64) for the whole run. The one exception was about 2 s around 68 s. The eyes were open in the closed and head-drop steps, and closed around 67-81 s, which falls between steps 5 and 7.

The person most likely did not follow the steps, as in the earlier cue runs. This run cannot tell a head drop from body movement, and it is not used for D-020.

## Change for the next run

`tools/capture_serial.py` now prints every board cue in the runner window (`>>> 4 Cam dien thoai ...`, and the calibration steps). A person can glance at the screen when a beep sounds; the log itself is unchanged.
