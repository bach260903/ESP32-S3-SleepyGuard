# Posture run 2 (D-020 data), 2026-12-15 23:37, evening, cues on the screen as well

Log `10-posture-2.log`, numbers only. The person followed the steps this time. Each action began about
2.5-2.8 s after its beep, because the person read the step on the screen first.

## Calibration

The first attempt failed on separation (median open 0.074, median closed 0.166). The second attempt
passed: median open **0.175**, median closed 0.403, threshold 0.289. The open level is high because the
person was reading the screen, which made the eyes look half closed.

## Posture per action

Values are relative to the calibration: eye distance d0 = 27.1 px, eye midpoint y = 67, pitch 0.463.
They are read in the frames where the action was actually happening, not at the cue time.

| Action | p(closed) | dy / d0 (+ = lower) | Face size | Pitch / pitch0 | Face |
| --- | --- | --- | --- | --- | --- |
| Eyes closed, upright | 0.5-1.0 | about 0 | 1.00 | 1.0 | kept |
| Phone at the chest | 0.5-1.0 | **+0.9** | 1.00 | **1.2-1.3** (up) | kept |
| Phone in the lap, leaning over it | 0.5-0.9 | **+1.4 to +1.5** | 0.95 | **1.1-1.2** (up) | kept, short gaps |
| Simulated sleep, head dropping | 0.3-0.6 at first, then 0.9-1.0 | -0.1 to -0.26 | **0.52-0.66** (smaller) | **0.57-0.76** (down) | lost after about 1 s |
| Lean forward | low | -0.77 (higher) | **1.18** | 1.0 | kept |
| Lean back | mixed | +0.2 | **0.66-0.81** | 0.6-0.8 | partly lost |

## What separates the actions in this run

- **Phone:** the whole face moves down by about one eye distance or more, keeps its size, and its pitch
  rises.
- **Head drop:** the pitch falls below 0.8 of the calibration value, the face gets smaller, then the face
  is lost. The eyes had started to close at the normal posture about 1.4 s before the drop.
- **Body lean forward or back:** the size changes by about 20-35% with little pitch change.

## Replay of a candidate rule

Eye decision with threshold 0.289 and hysteresis 0.10.

| Rule | Alarms in phone / lean steps |
| --- | --- |
| No posture gate | 4 (2 phone at the chest, 1 phone in the lap, 1 lean back) |
| Closure counts only while the posture is near the calibration, or when the head tips forward (pitch < 0.8). Once SUSPECT (750 ms) is reached, later moves do not cancel it. | 1 (the first part of "phone at the chest", before the face had moved) |

Without the gate, the simulated-sleep alarm comes about 2.8 s after its cue. It therefore falls in the
next window and is not visible in this per-step count.

## Limits

- One person, one try per action, and the sleep was simulated.
- The "open" steps also produced alarms, because the person was reading the screen. The screen should
  sit next to the camera at eye level.
- The rule is a candidate for D-020, not a decision. It needs host tests and a repeat run (in daylight)
  before it goes into the alert path.
