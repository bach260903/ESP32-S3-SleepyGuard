"""Feature 006 T009: read a labelled yawn run (CONFIG_BRINGUP_DETECT_EVAL_YAWN) and print, per step, the yawn
probability and the counted yawns. Labels: O mouth closed, Y yawn, T talking, S smiling; B = the first
moments of a step, not scored. A yawn counts for the Y step in which it ended or that just ended (1.5 s).
Pass: every Y step has a yawn and no yawn ends in an O, T or S step.

Usage: python tools/check_yawn_log.py build/board-run/yawn.log"""
import re
import statistics as st
import sys

FRAME = re.compile(r"EVAL_FRAME t=(\d+) lab=(\w) face=(\d) .*?py=(-?[\d.]+)")
CUE = re.compile(r"EVAL_CUE label=(\w) t=(\d+) .*?text=\"([^\"]*)\"")
YAWN = re.compile(r"EVAL_YAWN ms=(\d+) count=(\d+) t=(\d+)")
AFTER_MS = 1500


def analyse(lines):
    steps, frames, yawns = [], [], []
    for line in lines:
        if m := CUE.search(line):
            steps.append({"lab": m[1], "t": int(m[2]), "text": m[3], "p": [], "noface": 0, "yawns": []})
        elif m := FRAME.search(line):
            frames.append((int(m[1]), m[2], m[3] == "1", float(m[4])))
        elif m := YAWN.search(line):
            yawns.append((int(m[3]), int(m[1])))
    for t, lab, face, p in frames:
        s = next((s for s in reversed(steps) if t >= s["t"]), None)
        if s and lab == s["lab"]:
            if face and p >= 0:
                s["p"].append(p)
            else:
                s["noface"] += 1
    stray = 0
    for t, ms in yawns:
        i = next((i for i in range(len(steps) - 1, -1, -1) if t >= steps[i]["t"]), None)
        if i is None:
            stray += 1
            continue
        if steps[i]["lab"] != "Y" and i and steps[i - 1]["lab"] == "Y" and t < steps[i]["t"] + AFTER_MS:
            i -= 1
        steps[i]["yawns"].append(ms)
    return steps, stray


def main():
    with open(sys.argv[1], encoding="utf-8", errors="replace") as f:
        steps, stray = analyse(f)
    for s in steps:
        p = s["p"]
        med = f"{st.median(p):.2f}" if p else "-"
        hi = f"{100 * sum(x >= 0.6 for x in p) / len(p):.0f}%" if p else "-"
        print(f"{s['lab']}  frames {len(p):3d} (no face {s['noface']:3d})  median {med:>5}  >=0.6 {hi:>4}  "
              f"yawns {s['yawns']}  {s['text']}")
    ys = [s for s in steps if s["lab"] == "Y"]
    seen = sum(bool(s["yawns"]) for s in ys)
    false = stray + sum(len(s["yawns"]) for s in steps if s["lab"] != "Y")
    ok = bool(ys) and seen == len(ys) and false == 0
    print(f"YAWN_RUN {'PASS' if ok else 'FAIL'} yawns seen {seen}/{len(ys)}, false {false}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
