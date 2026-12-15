"""Check a feature 004 board log: a person followed SAY cues (tools/serial_scenario.py) in front of the
real camera, or the labelled eval mode (CONFIG_BRINGUP_DETECT_EVAL) logged EVAL_FRAME lines.

Cue runs (US1/US2): per cue segment the alert transitions on the board clock, then
  - every C segment (eyes closed several seconds) must reach ALARM,
  - O and '-' segments (eyes open, from 2 s after the cue) must have no ALARM (false alarm),
  - D (looking down, eyes open), S (short closure) and N (face out of the frame) are reported.
Eval runs (US3): per-frame accuracy by label (balanced accuracy at the firmware threshold and the best
threshold), face rate and frame rate. With a D-019 calibration in the log (CALIB_DONE), the eval is scored
at the calibrated threshold and, for comparison, at the fixed 0.80.
DETECT_REPORT lines give the frame rate with a face in view (SC-001) and the face rate.
Text only: the logs hold numbers, never image data (D-009).

Posture runs (D-020 data, CONFIG_BRINGUP_DETECT_EVAL_POSTURE): per step, the face size, position and
head pitch relative to the calibration, next to p(closed).
Usage: python check_detect_log.py <log> [--min-fps 10] [--threshold <fixed threshold>]
"""

import argparse
import re
import sys
from datetime import datetime

KV = re.compile(r"(\w+)=(\"[^\"]*\"|[^\s]+)")
LINE = re.compile(r"^(\S+) \| (.*)$")


def host_ms(ts: str) -> float:
    return datetime.fromisoformat(ts).timestamp() * 1000.0


def parse(path):
    rows = []
    for raw in open(path, encoding="utf-8", errors="replace"):
        m = LINE.match(raw.rstrip("\n"))
        if not m:
            continue
        try:
            h = host_ms(m.group(1))
        except ValueError:
            continue
        text = m.group(2)
        tag = None
        for t in ("SCENARIO_CUE", "ALERT_STATE", "ALERT_OBS", "ALERT_OUTPUT", "DETECT_REPORT", "DETECT_READY",
                  "EYE_DECISION", "EVAL_FRAME", "EVAL_CUE", "EVAL_DONE", "ALERT_ALARM_TIMEOUT", "ALERT_FAULT",
                  "CALIB_DONE", "CALIB_FAIL", "CALIB_MONITOR", "CALIB_EVENT", "EVAL_ALERT", "EVAL_EYE", "REPLAY_CALIB"):
            i = text.find(t + " ")
            if i >= 0 or text.endswith(t):
                tag = t
                d = dict((k, v.strip('"')) for k, v in KV.findall(text[i:] if i >= 0 else ""))
                if tag == "SCENARIO_CUE":
                    d["text"] = text.split("text=", 1)[1] if "text=" in text else ""
                break
        if tag:
            d["tag"] = tag
            d["host"] = h
            rows.append(d)
    return rows


def board_offset(rows):
    """host ms - board ms, the smallest seen on alert lines (least latency)."""
    offs = [r["host"] - int(r["at_ms"]) for r in rows if "at_ms" in r and r["tag"] in ("ALERT_STATE", "ALERT_OBS", "ALERT_OUTPUT")]
    return min(offs) if offs else None


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("log")
    ap.add_argument("--min-fps", type=float, default=10.0, help="frame rate needed with a face in view (SC-001)")
    ap.add_argument("--threshold", type=float, default=None,
                    help="fixed threshold; default: the calibrated one from CALIB_DONE, else 0.80")
    ap.add_argument("--grace-ms", type=int, default=2000, help="ignored after each cue (reaction time)")
    ap.add_argument("--from-ms", type=int, default=0, help="eval runs: score frames from this board time on")
    a = ap.parse_args()
    rows = parse(a.log)
    ok = True
    calib = [r for r in rows if r["tag"] == "CALIB_DONE"]
    fails = [r for r in rows if r["tag"] == "CALIB_FAIL"]
    for f in fails:
        print(f"INFO calibration attempt {f.get('attempt')} failed: reason={f.get('reason')} "
              f"med_open={f.get('med_open')} med_closed={f.get('med_closed')}")
    if calib:
        cd = calib[-1]
        print(f"CALIB thr={cd.get('thr')} med_open={cd.get('med_open')} med_closed={cd.get('med_closed')} "
              f"n_open={cd.get('n_open')} n_closed={cd.get('n_closed')} attempts={cd.get('attempts')} default={cd.get('default')}")
    if a.threshold is None:
        a.threshold = float(calib[-1]["thr"]) if calib else 0.80

    def check(cond, text):
        nonlocal ok
        print(("PASS " if cond else "FAIL ") + text)
        ok = ok and cond

    ready = [r for r in rows if r["tag"] == "DETECT_READY"]
    if ready:
        r = ready[-1]
        check(r.get("face_model") == "ok" and r.get("eye_model") == "ok" and r.get("selftest") == "PASS",
              f"models ready: face={r.get('face_model')} eye={r.get('eye_model')} selftest={r.get('selftest')} "
              f"load_ms={r.get('load_ms')}")

    # ---------------- frame rate and face rate (DETECT_REPORT)
    reps = [r for r in rows if r["tag"] == "DETECT_REPORT"]
    if reps:
        face_w = [r for r in reps if float(r["face_pct"]) >= 90.0]
        an = sum(int(r["analyzed"]) for r in reps)
        broken = sum(int(r["broken"]) for r in reps)
        face_frames = sum(int(r["analyzed"]) * float(r["face_pct"]) / 100.0 for r in reps)
        print(f"DETECT_REPORT windows={len(reps)} analyzed={an} broken={broken} face_rate={100.0 * face_frames / max(1, an):.1f}% "
              f"ms_mean={sum(float(r['ms_mean']) for r in reps) / len(reps):.1f} ms_max={max(float(r['ms_max']) for r in reps):.1f}")
        if face_w:
            fps = [float(r["fps"]) for r in face_w]
            check(min(fps) >= a.min_fps, f"frame rate with a face in view (>= 90% of frames): min {min(fps):.2f} "
                                         f"mean {sum(fps) / len(fps):.2f} fps over {len(face_w)} windows (>= {a.min_fps})")
        # single flagged frames (auto exposure at start, sudden movement) are dropped; a run of
        # EYE_BROKEN_RUN_FAULT of them is a camera fault, counted below
        check(broken <= 0.01 * max(1, an), f"garbled-frame check: {broken} of {an} frames flagged (<= 1%)")
        garbled = [r for r in rows if r["tag"] == "EYE_DECISION" and r.get("obs") == "CAMERA_FAULT"]
        print(f"INFO FRAME_GARBLED faults: {len(garbled)}")

    # ---------------- cue runs
    cues = [r for r in rows if r["tag"] == "SCENARIO_CUE"]
    off = board_offset(rows)
    if cues and off is not None:
        end_host = rows[-1]["host"]
        states = [r for r in rows if r["tag"] == "ALERT_STATE"]
        obs = [r for r in rows if r["tag"] == "ALERT_OBS" and r.get("result") == "accepted"]
        outs = [r for r in rows if r["tag"] == "ALERT_OUTPUT"]
        caught = []
        false_open = []
        down_alarms = 0
        print("segments (board ms; delays from the cue):")
        for i, c in enumerate(cues):
            b0 = c["host"] - off
            b1 = (cues[i + 1]["host"] if i + 1 < len(cues) else end_host) - off
            lab = c.get("label", "-")
            seg_states = [s for s in states if b0 <= int(s["at_ms"]) < b1]
            alarms = [int(s["at_ms"]) for s in seg_states if s["to"] == "ALARM"]
            first_closed = next((int(o["at_ms"]) for o in obs if o.get("kind") == "CLOSED" and b0 <= int(o["at_ms"]) < b1), None)
            late = [t for t in alarms if t >= b0 + a.grace_ms]
            beeps = sum(1 for o in outs if b0 + a.grace_ms <= int(o["at_ms"]) < b1 and o.get("buzzer") == "1")
            path = " > ".join(s["to"] for s in seg_states) or "-"
            desc = (f"  [{lab}] {(b1 - b0) / 1000:5.1f} s  closed_obs={'%d ms' % (first_closed - b0) if first_closed else '-'}"
                    f"  alarm={'%d ms' % (alarms[0] - b0) if alarms else '-'}  phases: {path}")
            if lab in ("O", "-"):
                desc += f"  buzzer_on_edges={beeps}"
                if late:
                    false_open.append((lab, late))
            if lab == "D":
                desc += f"  buzzer_on_edges={beeps}"
                down_alarms += len(late)
            if lab == "C":
                caught.append(bool(alarms))
            print(desc + f"  | {c.get('text', '')[:60]}")
        if caught:
            check(all(caught), f"every closure segment reached ALARM ({sum(caught)}/{len(caught)})")
        check(not false_open, f"no ALARM with the eyes open (false alarms: {false_open})")
        print(f"INFO looking down with the eyes open: {down_alarms} ALARM transitions")

    # ---------------- eval runs (US3)
    frames = [r for r in rows if r["tag"] == "EVAL_FRAME"]
    if frames:
        if a.from_ms:
            print(f"EVAL scoring from board time {a.from_ms} ms (earlier frames reported per segment only)")
        # per segment: mean p(closed) and the share at or above the threshold
        seg, cur = [], None
        for r in rows:
            if r["tag"] == "EVAL_CUE":
                cur = {"lab": r.get("label"), "t": int(r.get("t", 0)), "p": []}
                seg.append(cur)
            elif r["tag"] == "EVAL_FRAME" and cur is not None and r.get("lab") in ("O", "C") and r.get("eye_ok") == "1":
                cur["p"].append(float(r["p"]))
        for sgm in seg:
            if sgm["p"]:
                hi = sum(v >= a.threshold for v in sgm["p"]) / len(sgm["p"])
                print(f"  segment {sgm['lab']} from {sgm['t']:6d} ms: frames={len(sgm['p']):3d} mean_p={sum(sgm['p']) / len(sgm['p']):.2f} "
                      f"share>={a.threshold:.2f}: {hi:.2f}")
        lab_frames = [f for f in frames if f.get("lab") in ("O", "C") and int(f.get("t", 0)) >= a.from_ms]
        face = sum(int(f["face"]) for f in lab_frames)
        print(f"EVAL frames={len(frames)} labelled={len(lab_frames)} face_rate={100.0 * face / max(1, len(lab_frames)):.1f}%")
        usable = [f for f in lab_frames if f.get("eye_ok") == "1" and f.get("broken") == "0"]

        def bal_acc(thr):
            o = [f for f in usable if f["lab"] == "O"]
            c = [f for f in usable if f["lab"] == "C"]
            if not o or not c:
                return 0.0, 0, 0
            tn = sum(float(f["p"]) < thr for f in o)
            tp = sum(float(f["p"]) >= thr for f in c)
            return 0.5 * (tn / len(o) + tp / len(c)), len(o), len(c)

        # SC-002/SC-003 belong to the eyes run; in a posture run the few O/C steps only give a hint
        posture_run = any(f.get("lab") not in ("O", "C", "B", "K") for f in frames)
        judge = (lambda cond, text: print(f"INFO (eyes-run criterion) {'met' if cond else 'not met'}: {text}")) \
            if posture_run else check
        acc, no, nc = bal_acc(a.threshold)
        best = max((bal_acc(t / 100.0)[0], t / 100.0) for t in range(10, 96, 2))
        judge(acc >= 0.95, f"balanced accuracy at {a.threshold:.3f}: {100 * acc:.1f}% (open {no}, closed {nc} frames; "
                           f"best {100 * best[0]:.1f}% at {best[1]:.2f})")
        if abs(a.threshold - 0.80) > 1e-6:
            print(f"INFO for comparison, fixed 0.80: {100 * bal_acc(0.80)[0]:.1f}%")
        judge(100.0 * face / max(1, len(lab_frames)) >= 98.0, "face found in >= 98% of the labelled frames")
    # ---------------- posture runs (D-020 data): head drop vs body movement, relative to the calibration
    if frames and any(f.get("lab") not in ("O", "C", "B", "K") for f in frames):
        ev = {}
        for r in rows:
            if r["tag"] == "CALIB_EVENT":
                ev[r.get("ev")] = int(r["at_ms"])
        base = [f for f in frames if f.get("lab") == "K" and f.get("face") == "1" and "CUE_OPEN" in ev and
                "CUE_CLOSE" in ev and ev["CUE_OPEN"] + 1000 <= int(f["t"]) < ev["CUE_CLOSE"]]
        if base and "pit" in base[0]:
            med = lambda v: sorted(v)[len(v) // 2]
            d0 = med([float(f["d"]) for f in base])
            cx0 = med([float(f["cx"]) for f in base])
            cy0 = med([float(f["cy"]) for f in base])
            pit0 = med([float(f["pit"]) for f in base])
            print(f"POSTURE baseline (calibration, eyes open): d={d0:.1f} px cx={cx0:.0f} cy={cy0:.0f} pit={pit0:.3f}")
            print("  lab  frames face%  mean_p  p>=thr  scale  dx/d0  dy/d0  pit/pit0  yaw   away%  nod%")
            seg, cur = [], None
            for r in rows:
                if r["tag"] == "EVAL_CUE":
                    cur = {"lab": r.get("label"), "text": r.get("text", ""), "f": []}
                    seg.append(cur)
                elif r["tag"] == "EVAL_FRAME" and cur is not None and r.get("lab") not in ("B", "K"):
                    cur["f"].append(r)
            for sg in seg:
                fr = sg["f"]
                if not fr:
                    continue
                fc = [f for f in fr if f.get("face") == "1"]
                fe = [f for f in fc if f.get("eye_ok") == "1"]
                if not fc:
                    print(f"  {sg['lab']:>3}  {len(fr):6d}   0.0       -       -      -      -      -         -     -")
                    continue
                ps = [float(f["p"]) for f in fe] or [0.0]
                print(f"  {sg['lab']:>3}  {len(fr):6d} {100.0 * len(fc) / len(fr):5.1f}  {sum(ps) / len(ps):6.2f}  "
                      f"{sum(v >= a.threshold for v in ps) / len(ps):6.2f}  {med([float(f['d']) for f in fc]) / d0:5.2f}  "
                      f"{(med([float(f['cx']) for f in fc]) - cx0) / d0:5.2f}  {(med([float(f['cy']) for f in fc]) - cy0) / d0:5.2f}  "
                      f"{med([float(f['pit']) for f in fc]) / pit0 if pit0 else 0.0:8.2f}  {med([float(f['yaw']) for f in fc]):5.2f}"
                      f"  {100.0 * sum(f.get('pose') == 'A' for f in fc) / len(fc):5.1f}  {100.0 * sum(f.get('pose') == 'D' for f in fc) / len(fc):4.1f}")
            lag = 2000  # people start an action about 2-3 s after its beep
            cue_t = [(r.get("label"), int(r["t"])) for r in rows if r["tag"] == "EVAL_CUE"]
            # for comparison: closures that would reach ALARM without the D-020 gate (threshold and hysteresis only)
            if any("pose" in f for f in frames):
                def replay_no_gate(hyst=0.10, alarm=1500):
                    state, since, out = None, 0, []
                    for f in frames:
                        if f.get("face") != "1" or f.get("eye_ok") != "1" or f.get("broken") == "1":
                            continue
                        t, p = int(f["t"]), float(f["p"])
                        new = "C" if p >= a.threshold else ("O" if p < a.threshold - hyst else state)
                        if new != state:
                            state = new
                            if state == "C":
                                since = t
                        if state == "C" and t - since >= alarm and (not out or out[-1] != since):
                            out.append(since)
                    return out
                al = replay_no_gate()
                parts = []
                for i, (lab, t0) in enumerate(cue_t):
                    t1 = cue_t[i + 1][1] if i + 1 < len(cue_t) else 10 ** 12
                    parts.append(f"{lab}:{sum(t0 + lag <= x < t1 + lag for x in al)}")
                print(f"  ALARM by step (no gate, closure start, {lag} ms reaction): " + " ".join(parts))
            # the board ran the normal eye decision (with the posture gate) and alert logic silently;
            # tools/replay_eval_log.c writes the same lines for an older log (REPLAY_CALIB marks it)
            if any(r["tag"] in ("EVAL_ALERT", "EVAL_EYE") for r in rows):
                alarms = [int(r["since"]) for r in rows if r["tag"] == "EVAL_ALERT" and r.get("to") == "ALARM"]
                cancels = sum(r["tag"] == "EVAL_EYE" and r.get("cancel") == "1" for r in rows)
                by, parts = {}, []
                for i, (lab, t0) in enumerate(cue_t):
                    t1 = cue_t[i + 1][1] if i + 1 < len(cue_t) else 10 ** 12
                    n = sum(t0 + lag <= x < t1 + lag for x in alarms)
                    by.setdefault(lab, []).append(n)
                    parts.append(f"{lab}:{n}")
                src = "replay of today's C code" if any(r["tag"] == "REPLAY_CALIB" for r in rows) else "board"
                expired = sum(r["tag"] == "EVAL_EYE" and r.get("expired") == "1" for r in rows)
                print(f"  ALARM by step ({src}, normal decision path, closure start, {lag} ms reaction): "
                      + " ".join(parts) + f"  (posture cancels: {cancels}, holds run out: {expired})")
                check(all(n == 0 for lab in "HLF" for n in by.get(lab, [])),
                      f"SC-009 phone at the chest, phone in the lap, lean forward: no ALARM ({src})")
                check(all(by.get(lab) and all(n >= 1 for n in by[lab]) for lab in "CN"),
                      f"SC-009 eyes closed sitting upright, simulated head drop: ALARM ({src})")
                if "P" in by:
                    check(all(n >= 1 for n in by["P"]),
                          f"SC-009 long look at the phone: ALARM, the gate only delays it ({src})")
    print("DETECT_CHECK", "PASS" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
