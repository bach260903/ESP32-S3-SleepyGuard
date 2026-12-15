# T011 check: labelled eval runs, without and with glasses (2026-12-15 20:08-20:13, evening, room light)

Build: `CONFIG_BRINGUP_DETECT_EVAL=y` (board cues: 3 beeps start, 1 beep open, 2 beeps close; 8 s open /
5 s closed x 6; the first 1000 ms after each cue are not scored). Logs `06-eval-noglasses.log`,
`06-eval-glasses.log`; numbers only. Scored with `tools/check_detect_log.py` and a threshold sweep.

| Run | Face found | Eye distance | Balanced accuracy at 0.80 | Best threshold |
| --- | --- | --- | --- | --- |
| No glasses, whole run | 99.7% | ~26 px | 78.8% | - |
| No glasses, after the cues were understood (from 47.8 s, 3 cycles) | 99.8% | ~27 px | **98.0%** (open 96%, closed 100%) | 0.80 |
| Glasses, whole run | 99.8% | ~26 px | **50.0%** (open 100%, closed 0%) | 97.7% at 0.10-0.15 |

Frame rate in eval mode: about 18 fps (analysis 21.8 ms per frame while tracking).

## Notes

- No glasses: the person did not understand the beep meaning at first (said so afterwards). The first
  cycles mix open and closed, so the whole-run figure is not a model result. Once the cues were followed,
  open eyes gave p(closed) 0.00-0.07 and closed eyes 1.00. The remaining 4% open errors are blinks inside
  the open segments.
- Glasses: open eyes stay at p 0.00-0.04, but closed eyes behind the lenses only reach 0.25-0.61
  (median 0.42; left 0.56, right 0.29). At the 0.80 threshold **no closure is detected**: a sleeping
  driver with these glasses in this light would get no alarm. Spike 003 measured 99.8% at 0.80 with
  glasses in daylight (2026-12-14), so the closed-eye score behind glasses depends on the light
  (lens reflections from the room lamp are likely).
- SC-002 (>= 95% with and without glasses) is therefore met without glasses only. Decision needed
  before T012: daylight re-run with glasses, a per-driver threshold, or another remedy.
