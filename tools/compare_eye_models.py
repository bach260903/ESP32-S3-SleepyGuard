"""Eye models v2 and v4, their mean (what the firmware uses, D-033), and the whole field against the enlarged view, on one
labelled run of CONFIG_BRINGUP_DETECT_EVAL_POSES. All of them read the same eyes in the same light.

EVAL_FRAME: p= what the firmware uses, q= v2, w= v4, z= zoom of the picture (with CONFIG_BRINGUP_FACE_ZOOM every step is
measured half in one view, half in the other). Logs before D-033 have no w=: p= is v4 there.

When were the eyes really closed? People react to the beep after 0.5 to 3.5 s, and now and then not at all, so the label
of the step is not the truth. The state is taken to change when both models read the new state for 3 pictures in a row (so
neither is favoured); 0.25 s around that moment are left out; a step without such a moment is left out. Everything after
it counts, however the models read it.

Every combination gets its own threshold, the middle of the medians of open and closed eyes in the first pose (head
straight), as the calibration does. Counted are the poses after it. Glancing down is shown but not counted: the lids cover
the eyes. "turned": the head turned more than 0.25 from the first pose (there D-030 holds a closure back for 5 s).
Pictures of one step are alike: look at the steps too, not only at the percentages.

Usage: python tools/compare_eye_models.py <log> [<log> ...]"""

import argparse
import re
from statistics import mean, median

CUE = re.compile(r'EVAL_CUE label=(\w) t=(\d+) .*?text="([^"]*)"')
NUM = re.compile(r"(\w+)=(-?[\d.]+)")
MAX_YAW = 0.25
MARGIN_MS = 250
IN_A_ROW = 3
MODELS = ("ca hai", "v2", "v4")
VIEWS = {"wide": "toan khung", "near": "phong to"}


def auc(open_p, closed_p):
    if not open_p or not closed_p:
        return float("nan")
    return sum((c > o) + 0.5 * (c == o) for o in open_p for c in closed_p) / (len(open_p) * len(closed_p))


def read(path):
    """steps: [label, text, frames]; a frame has t, the three readings, yaw, d (whole-field pixels), view"""
    cues, frames = [], []
    for line in open(path, encoding="utf-8", errors="replace"):
        m = CUE.search(line)
        if m:
            cues.append((int(m[2]), m[1], m[3]))
        elif "EVAL_FRAME " in line:
            d = dict(NUM.findall(line.split("EVAL_FRAME ", 1)[1]))
            if d.get("face") != "1" or d.get("eye_ok") != "1" or "q" not in d:
                continue
            v2 = float(d["q"])
            v4 = float(d["w"]) if "w" in d else float(d["p"])
            frames.append({"t": int(d["t"]), "v2": v2, "v4": v4, "ca hai": 0.5 * (v2 + v4), "yaw": float(d["yaw"]),
                           "d": float(d["d"]), "view": "near" if float(d.get("z", 1)) > 1.05 else "wide"})
    steps = []
    for i, (t, lab, text) in enumerate(cues):
        end = cues[i + 1][0] if i + 1 < len(cues) else t + 5000
        steps.append([lab, text, [f for f in frames if t <= f["t"] < end], t])
    return [s for s in steps if s[0] in "OCTS"]


def change_at(frames, closed, thr):
    """time at which both models have the new state, for IN_A_ROW pictures in a row"""
    run = 0
    for i, f in enumerate(frames):
        ok = all((f[m] >= thr[m]) == closed for m in ("v2", "v4"))
        run = run + 1 if ok else 0
        if run == IN_A_ROW:
            return frames[i - IN_A_ROW + 1]["t"]
    return None


def label(steps, thr):
    """[(step text, closed, frame), ...] with the true state; texts of the steps left out"""
    out, dropped, was_closed = [], [], False
    for lab, text, frames, _ in steps:
        closed = lab == "C"
        at = change_at(frames, closed, thr) if closed != was_closed or lab in "OC" else (frames[0]["t"] if frames else None)
        if at is None:
            dropped.append(text)
            was_closed = None
            continue
        for f in frames:
            if f["t"] >= at + MARGIN_MS or (closed == was_closed and lab in "TS"):
                out.append((text, closed, f))
            elif was_closed is not None and f["t"] < at - MARGIN_MS:
                out.append((text, was_closed, f))
        was_closed = closed
    return out, dropped


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("logs", nargs="+")
    for path in ap.parse_args().logs:
        steps = read(path)
        pose = steps[0][1].split(":")[0] if steps else ""
        n = next((i for i, s in enumerate(steps) if s[1].split(":")[0] != pose), len(steps))
        first = {lab: [f for s in steps[:n] if s[0] == lab for f in s[2]] for lab in "OC"}
        if len(first["O"]) < 20 or len(first["C"]) < 20:
            print("%s: khong du so lieu. Tu the dau (%s) can thay mat ca luc nham lan luc mo mat." % (path, pose or "Thang"))
            continue
        # a rough threshold to find the true moments: the lowest and the highest fifth of the first pose
        rough = {}
        for m in MODELS:
            v = sorted(f[m] for f in first["O"] + first["C"])
            rough[m] = 0.5 * (v[len(v) // 10] + v[-1 - len(v) // 10])
        data, dropped = label(steps, rough)
        in_first = {s[1] for s in steps[:n]}
        base = [f for t, c, f in data if t in in_first and not c]
        yaw0 = median(f["yaw"] for f in base)
        views = [v for v in VIEWS if any(f["view"] == v for _, _, f in data)]
        print("%s: khoang cach hai mat %.0f px" % (path, median(f["d"] for _, _, f in data)))
        if dropped:
            print("  bo qua (khong thay mat doi trang thai): " + "; ".join(dropped))
        thr = {}
        for view in views:
            for m in MODELS:
                o = [f[m] for t, c, f in data if t in in_first and not c and f["view"] == view]
                c_ = [f[m] for t, c, f in data if t in in_first and c and f["view"] == view]
                if len(o) < 10 or len(c_) < 10:
                    print("  %s, %s: tu the dau qua it anh (%d mo, %d nham)" % (m, VIEWS[view], len(o), len(c_)))
                    continue
                thr[m, view] = min(0.80, max(0.20, 0.5 * (median(o) + median(c_))))
                print("  %-6s %-10s mat mo %.2f, mat nham %.2f, nguong %.2f" % (m, VIEWS[view], median(o), median(c_), thr[m, view]))
        used = [(t, c, f) for t, c, f in data if t not in in_first and "Liec mat xuong" not in t]
        texts = list(dict.fromkeys(t for t, _, _ in data))
        print("  trung vi (phan doc la nham), * = mat nham that")
        for t in texts:
            for c in (True, False):
                row = ""
                for m in MODELS:
                    for view in views:
                        p = [f[m] for u, k, f in data if u == t and k == c and f["view"] == view]
                        row += "  %4s" % "-" if not p or (m, view) not in thr else "  %.2f(%3.0f%%)" % (
                            median(p), 100 * mean(v >= thr[m, view] for v in p))
                if any(u == t and k == c for u, k, _ in data):
                    print("   %s%-24s%s" % ("*" if c else " ", t[:24], row))
        print("   cot: " + ", ".join("%s %s" % (m, VIEWS[v]) for m in MODELS for v in views))
        total = {}
        for tag, keep in (("nhin thang", lambda f: abs(f["yaw"] - yaw0) <= MAX_YAW), ("quay dau", lambda f: abs(f["yaw"] - yaw0) > MAX_YAW)):
            for (m, view), th in thr.items():
                o = [f[m] for _, c, f in used if not c and f["view"] == view and keep(f)]
                c_ = [f[m] for _, c, f in used if c and f["view"] == view and keep(f)]
                if len(o) < 10 or len(c_) < 10:
                    continue
                a, b = mean(v >= th for v in o), mean(v < th for v in c_)
                total.setdefault((m, view), []).append(50 * (a + b))
                print("  %-10s %-6s %-10s mat mo doc nham %4.1f %% (%3d)  mat nham doc nham %4.1f %% (%3d)  AUC %.3f" % (
                    tag, m, VIEWS[view], 100 * a, len(o), 100 * b, len(c_), auc(o, c_)))
        if total:
            print("  Sai trung binh, nhin thang + quay dau (cang thap cang tot): " + ", ".join(
                "%s %s %.0f %%" % (m, VIEWS[v], mean(e)) for (m, v), e in sorted(total.items(), key=lambda x: mean(x[1]))))


if __name__ == "__main__":
    main()
