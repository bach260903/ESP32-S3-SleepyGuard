"""Summarise build/face-eye-spike/spike.log (numbers only).
Usage: python analyze_log.py <spike.log>"""
import re
import sys
from statistics import mean, pstdev


def kv(line):
    return dict(re.findall(r"(\w+)=([^\s]+)", line))


def main(path):
    lines = [l.split(" | ", 1)[-1].rstrip() for l in open(path, encoding="utf-8", errors="replace")]
    print("== Camera A/B")
    for l in lines:
        if l.startswith("SPIKE_CAM "):
            d = kv(l)
            extra = f" glare%={d.get('eye_glare_pct','-')} side={d.get('box_side','-')}+-{d.get('box_side_sd','-')}"
            print(f"  {d['v']:<12}{extra} fps={d['fps']:>5} kp%={d['kp_pct']:>5} track%={d['track_pct']:>5} "
                  f"eye_ok%={d['eye_ok_pct']:>5} eye_dist={d['eye_dist_px']:>5} ms_track={d['ms_track']:>5} "
                  f"ms_acq={d['ms_acq']:>6} luma={d['luma']:>5} dark%={d['dark_pct']} bright%={d['bright_pct']} "
                  f"espdet_no_kp={d['espdet_no_kp']}")
        elif l.startswith(("SPIKE_BEST", "SPIKE_CAMSUM", "SPIKE_CAM_BAD", "SPIKE_CALIB", "SPIKE_FEAT", "SPIKE_ERROR",
                           "SPIKE_NOTE", "SPIKE_FREE")):
            print("  " + l)

    # per-eye separability from the calibration frames
    eye = [kv(l) for l in lines if l.startswith("SPIKE_EYE ")]
    used = [d for d in eye if d.get("use") == "1"]
    if used:
        print("== Calibration frames: %d total, %d used" % (len(eye), len(used)))
        names = ["std", "vgrad", "dark", "std_r", "vgrad_r", "dark_r"][: len(used[0]["L"].split(","))]
        if "gl" in used[0]:
            gl = [max(map(float, d["gl"].split(","))) for d in eye]
            rd = [d.get("rd", "1,1") for d in eye]
            fr = [sum(map(int, d.get("fr", "0,0").split(","))) for d in eye]
            print("  glare: max-eye mean=%.2f, frames with an unreadable eye=%d/%d, frames with frame-rim rows=%d"
                  % (mean(gl), sum("0" in r for r in rd), len(rd), sum(f > 0 for f in fr)))
        for side in ("L", "R"):
            for i, n in enumerate(names):
                o = [float(d[side].split(",")[i]) for d in used if d["lab"] == "O"]
                c = [float(d[side].split(",")[i]) for d in used if d["lab"] == "C"]
                if len(o) > 2 and len(c) > 2:
                    sep = abs(mean(o) - mean(c)) / (pstdev(o) + pstdev(c) + 1e-9)
                    print(f"  {side} {n:<6} open={mean(o):.4f}+-{pstdev(o):.4f} closed={mean(c):.4f}+-{pstdev(c):.4f} sep={sep:.2f}")

    if used and "cnn" in used[0]:
        o = [sum(map(float, d["cnn"].split(","))) / 2 for d in used if d["lab"] == "O"]
        c = [sum(map(float, d["cnn"].split(","))) / 2 for d in used if d["lab"] == "C"]
        if len(o) > 2 and len(c) > 2:
            sep = abs(mean(o) - mean(c)) / (pstdev(o) + pstdev(c) + 1e-9)
            acc = (sum(v <= 0.5 for v in o) + sum(v > 0.5 for v in c)) / (len(o) + len(c))
            bal = 0.5 * (sum(v <= 0.5 for v in o) / len(o) + sum(v > 0.5 for v in c) / len(c))
            print("  CNN p(closed): open=%.3f+-%.3f closed=%.3f+-%.3f sep=%.2f acc@0.5=%.1f%% balanced=%.1f%%"
                  % (mean(o), pstdev(o), mean(c), pstdev(c), sep, 100 * acc, 100 * bal))
        for key, label in (("cnn", "primary"), ("sh", "shadow")):
            if key not in used[0] or used[0][key].startswith("-1"):
                continue
            o = [sum(map(float, d[key].split(","))) / 2 for d in used if d["lab"] == "O"]
            c = [sum(map(float, d[key].split(","))) / 2 for d in used if d["lab"] == "C"]
            if len(o) < 3 or len(c) < 3:
                continue
            auc = sum((x > y) + 0.5 * (x == y) for x in c for y in o) / (len(c) * len(o))
            rows = []
            for t in (0.5, 0.6, 0.7, 0.8, 0.9):
                rows.append("%.1f:%.1f%%" % (t, 50 * (sum(v < t for v in o) / len(o) + sum(v >= t for v in c) / len(c))))
            best = max((50 * (sum(v < t for v in o) / len(o) + sum(v >= t for v in c) / len(c)), t)
                       for t in [i / 100 for i in range(5, 96)])
            print("  model %-7s AUC=%.3f balanced %s best=%.1f%%@%.2f" % (label, auc, " ".join(rows), best[0], best[1]))
        ms = [float(d["cnn_ms"]) for d in used if "cnn_ms" in d]
        if ms:
            print("  CNN time per eye: %.2f ms" % mean(ms))
    for l in lines:
        if l.startswith(("SPIKE_CNN", "SPIKE_MODEL")):
            print("  " + l)
    run = [kv(l) for l in lines if l.startswith("SPIKE_RUN ")]
    if run:
        print("== Free run: %d frames" % len(run))
        ok = [d for d in run if d["ok"] == "1"]
        print("  eye readable: %.1f%%" % (100.0 * len(ok) / len(run)))
        if "face" in run[0]:
            print("  face with keypoints: %.1f%%" % (100.0 * sum(d["face"] == "1" for d in run) / len(run)))
        # frame accuracy, skipping 700 ms after every change of the expected label
        changes, prev = [], None
        for d in run:
            if d["exp"] != prev:
                changes.append(int(d["t"]))
                prev = d["exp"]
        def settled(t):
            return all(not (0 <= t - c < 700) for c in changes)
        sel = [d for d in ok if settled(int(d["t"])) and d["exp"] != "B"]  # B = free blinking, unlabelled
        if sel:
            hit = sum((d["closed"] == "1") == (d["exp"] == "C") for d in sel)
            print("  eye state accuracy (settled frames): %.1f%% of %d" % (100.0 * hit / len(sel), len(sel)))
        # alarms per expected closure
        segs, cur = [], None
        for d in run:
            t = int(d["t"])
            if d["exp"] == "C" and cur is None:
                cur = [t, t]
            elif d["exp"] == "C":
                cur[1] = t
            elif cur is not None:
                segs.append(cur)
                cur = None
        if cur:
            segs.append(cur)
        for s, e in segs:
            alarm = [int(d["t"]) for d in run if s <= int(d["t"]) <= e + 400 and d["st"] == "ALARM"]
            dur = e - s
            if alarm:
                print(f"  closure {s/1000:.1f}-{e/1000:.1f}s ({dur} ms): ALARM after {alarm[0]-s} ms")
            else:
                print(f"  closure {s/1000:.1f}-{e/1000:.1f}s ({dur} ms): no ALARM")
        false_alarm = [int(d["t"]) for d in run if d["exp"] in ("O", "B") and d["st"] == "ALARM"
                       and settled(int(d["t"])) and not any(e < int(d["t"]) <= e + 1000 for _, e in segs)]
        print("  ALARM frames while eyes expected open: %d" % len(false_alarm))
        blink = [d for d in run if d["exp"] == "B"]
        if blink:
            print("  blink segment: %d frames, %d with eyes closed, ALARM frames %d" % (
                len(blink), sum(d["closed"] == "1" for d in blink), sum(d["st"] == "ALARM" for d in blink)))
        warn = [d for d in run if d["st"] == "WARN"]
        print("  WARN (PERCLOS) frames: %d, last perclos %.2f" % (len(warn), float(run[-1].get("perclos", 0))))
        if "pit" in run[0]:
            for lab in ("O", "C", "B"):
                v = [float(d["pit"]) for d in run if d["exp"] == lab and d["face"] == "1"]
                if v:
                    print("  head pitch proxy exp=%s: mean %.2f sd %.2f min %.2f max %.2f" % (
                        lab, mean(v), (sum((x - mean(v)) ** 2 for x in v) / len(v)) ** 0.5, min(v), max(v)))
        ms = [float(d["ms"]) for d in run]
        print("  pipeline ms mean=%.1f max=%.1f" % (mean(ms), max(ms)))


if __name__ == "__main__":
    main(sys.argv[1])
