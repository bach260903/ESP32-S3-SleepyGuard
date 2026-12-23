"""Two eye models, and the whole field against the enlarged view, on one labelled run.

The run: CONFIG_BRINGUP_DETECT_EVAL_POSES with CONFIG_BRINGUP_EYE_COMPARE (EVAL_FRAME p= new model, q= the one before)
and, if wanted, CONFIG_BRINGUP_FACE_ZOOM (z= zoom of the picture; every step is measured half in one view, half in the
other). All of them read the same eyes in the same light.

Every combination gets its own threshold from the first pose (head straight, eyes closed and open twice), by its own
rule: the middle of the medians (D-019) for the old model, the middle but at most 0.30 above the open eyes (D-027) for
the new one. Counted are the steps after this pose, from 1.5 s after each beep. Glancing down is shown but not counted:
the lids cover the eyes. "ahead": only pictures with the head turned less than 0.25 from the first pose (D-030 holds the
others back). Pictures of one step are alike: look at the steps too, not only at the percentages.

Usage: python tools/compare_eye_models.py <log> [<log> ...]"""

import argparse
import re
from statistics import mean, median

CUE = re.compile(r'EVAL_CUE label=(\w) t=(\d+) .*?text="([^"]*)"')
NUM = re.compile(r"(\w+)=(-?[\d.]+)")
SETTLE_MS = 1500
MAX_YAW = 0.25
NAMES = {("new", "wide"): "v4 thuong", ("old", "wide"): "v2 thuong", ("new", "near"): "v4 phong to", ("old", "near"): "v2 phong to"}


def auc(open_p, closed_p):
    if not open_p or not closed_p:
        return float("nan")
    return sum((c > o) + 0.5 * (c == o) for o in open_p for c in closed_p) / (len(open_p) * len(closed_p))


def read(path):
    """[(label, text, [frame, ...]), ...]; a frame has t, new, old, yaw, d (whole-field pixels), view"""
    cues, frames = [], []
    for line in open(path, encoding="utf-8", errors="replace"):
        m = CUE.search(line)
        if m:
            cues.append((int(m[2]), m[1], m[3]))
        elif "EVAL_FRAME " in line:
            d = dict(NUM.findall(line.split("EVAL_FRAME ", 1)[1]))
            if d.get("face") != "1" or d.get("eye_ok") != "1" or "q" not in d:
                continue
            zoom = float(d.get("z", 1))
            frames.append({"t": int(d["t"]), "new": float(d["p"]), "old": float(d["q"]), "yaw": float(d["yaw"]),
                           "d": float(d["d"]), "view": "near" if zoom > 1.05 else "wide"})
    steps = []
    for i, (t, lab, text) in enumerate(cues):
        end = cues[i + 1][0] if i + 1 < len(cues) else t + 5000
        steps.append((lab, text, [f for f in frames if t + SETTLE_MS <= f["t"] < end]))
    return [s for s in steps if s[0] in "OCTS" and s[2]]


def threshold(model, p_open, p_closed):
    mo, mc = median(p_open), median(p_closed)
    thr = (mo + mc) / 2
    if model == "new":
        thr = min(thr, mo + 0.30)
    return mo, mc, min(0.80, max(0.20, thr))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("logs", nargs="+")
    for path in ap.parse_args().logs:
        steps = read(path)
        pose = steps[0][1].split(":")[0] if steps else ""
        n = next((i for i, s in enumerate(steps) if s[1].split(":")[0] != pose), len(steps))
        first = {lab: [f for s in steps[:n] if s[0] == lab for f in s[2]] for lab in "OC"}
        if not first["O"] or not first["C"]:
            print("%s: khong du so lieu. Tu the dau (Thang) can thay mat ca luc nham lan luc mo mat." % path)
            continue
        yaw0 = median(f["yaw"] for f in first["O"])
        views = [v for v in ("wide", "near") if any(f["view"] == v for s in steps for f in s[2])]
        print("%s: %d steps, eye distance %.0f px in the whole field" % (
            path, len(steps), median(f["d"] for s in steps for f in s[2])))
        thr = {}
        for view in views:
            for model in ("new", "old"):
                po = [f[model] for f in first["O"] if f["view"] == view]
                pc = [f[model] for f in first["C"] if f["view"] == view]
                if len(po) < 10 or len(pc) < 10:
                    print("  %-12s too few pictures in the first pose (%d, %d): left out" % (
                        NAMES[model, view], len(po), len(pc)))
                    continue
                mo, mc, thr[model, view] = threshold(model, po, pc)
                print("  %-12s open %.2f closed %.2f threshold %.2f" % (NAMES[model, view], mo, mc, thr[model, view]))

        print("  %-28s" % "median (share read closed)" + "".join("%20s" % NAMES[k] for k in thr))
        for lab, text, fs in steps:
            row = "  %s %-26s" % (lab, text[:26])
            for model, view in thr:
                p = [f[model] for f in fs if f["view"] == view]
                row += "%20s" % ("%.2f (%3.0f %%) n=%d" % (
                    median(p), 100 * mean(v >= thr[model, view] for v in p), len(p)) if p else "-")
            print(row)

        used = [s for s in steps[n:] if "Liec mat xuong" not in s[1]]
        summary = []
        for tag, keep in (("all", lambda f: True), ("ahead", lambda f: abs(f["yaw"] - yaw0) <= MAX_YAW)):
            for (model, view), th in thr.items():
                op = [f[model] for s in used if s[0] != "C" for f in s[2] if f["view"] == view and keep(f)]
                cl = [f[model] for s in used if s[0] == "C" for f in s[2] if f["view"] == view and keep(f)]
                if not op or not cl:
                    continue
                a, b = mean(v >= th for v in op), mean(v < th for v in cl)
                if tag == "all":
                    summary.append((50 * (a + b), NAMES[model, view]))
                right = total = 0
                for s in used:
                    p = [f[model] for f in s[2] if f["view"] == view and keep(f)]
                    if len(p) >= 5:
                        total += 1
                        right += (mean(v >= th for v in p) > 0.5) == (s[0] == "C")
                print("  %-5s %-12s open read closed %4.1f %% (%3d)  closed read open %4.1f %% (%3d)  mean %4.1f %%  "
                      "AUC %.3f  steps right %d/%d" % (tag, NAMES[model, view], 100 * a, len(op), 100 * b, len(cl),
                                                       50 * (a + b), auc(op, cl), right, total))
        if summary:
            print("  Sai trung binh (cang thap cang tot): " + ", ".join("%s %.0f %%" % (k, e) for e, k in sorted(summary)))


if __name__ == "__main__":
    main()
