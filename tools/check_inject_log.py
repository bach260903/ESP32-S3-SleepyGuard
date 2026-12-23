"""Feature 008 bench: scores a run of public pictures through the board (CONFIG_BRINGUP_DETECT_INJECT, INJ_RESULT
lines) against the labels of tools/make_inject_set.py. Numbers only.

Per view ("wide": whole field, "near": the face zoom), light, size and glasses: how often a face was found, how far the
eye points are from the true eyes (in eye distances), and how often the eyes are read right at p(closed) >= 0.5 (--thr); for the
yawning set how often p(yawning) >= 0.6 is right.

Usage: python tools/check_inject_log.py build/board-run/i01-inject.log build/board-run/inj/set1.json"""
import argparse
import json
import math
import re
from collections import defaultdict
from pathlib import Path

LINE = re.compile(r"INJ_RESULT id=(\d+) face=(\d) mode=(\d) eye_ok=(\d) broken=(\d) p=([\d.]+) pl=([\d.]+) pr=([\d.]+) "
                  r"d=([\d.]+) py=(-?[\d.]+) roll=(-?[\d.]+) ms=([\d.]+) rx_ms=\d+ kp=([\d,-]+)")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("log", type=Path)
    ap.add_argument("labels", type=Path)
    ap.add_argument("--thr", type=float, default=0.5, help="closed from here on (a calibrated driver has about 0.32, D-027)")
    a = ap.parse_args()
    info = json.loads(a.labels.read_text())
    seen = {}
    for m in LINE.finditer(a.log.read_text(encoding="utf-8", errors="replace")):
        seen[m[1]] = m
    groups = defaultdict(lambda: defaultdict(list))
    ms = []
    for ident, x in info.items():
        m = seen.get(ident)
        if m is None:
            continue
        g = groups[(x["label"] in "OC", x["glasses"], x["d"], x["light"], x["view"])]
        face, eye_ok, broken = m[2] == "1", m[4] == "1", m[5] == "1"
        g["face"].append(face)
        g["broken"].append(broken)
        if not face:
            continue
        ms.append(float(m[12]))
        kp = [int(v) for v in m[13].split(",")]
        d = math.dist(x["eyes"][0], x["eyes"][1])
        g["err"].append(max(math.dist(x["eyes"][0], kp[0:2]), math.dist(x["eyes"][1], kp[6:8])) / d)
        if x["label"] in "OC":
            if eye_ok:
                g[x["label"]].append((float(m[6]) >= a.thr) == (x["label"] == "C"))
        elif float(m[10]) >= 0:
            g[x["label"]].append((float(m[10]) >= 0.6) == (x["label"] == "Y"))
    pct = lambda v: "%5.1f %%" % (100 * sum(v) / len(v)) if v else "   -   "
    print(f"pictures {len(seen)}/{len(info)}, analysis with a face {sum(ms) / max(1, len(ms)):.1f} ms")
    for key in sorted(groups, key=str):
        eyes, glasses, d, light, view = key
        g = groups[key]
        err = sorted(g["err"])
        p90 = err[int(0.9 * (len(err) - 1))] if err else float("nan")
        wrong = sum(e > 0.35 for e in err)
        one, two = ("O", "C") if eyes else ("N", "Y")
        print("%-5s glasses=%d d=%2.0f %-6s %-4s n=%3d face %s broken=%d eye point error p50 %.2f p90 %.2f other place=%d | %s right %s (%d)  %s right %s (%d)" % (
            "eyes" if eyes else "mouth", glasses, d, light, view, len(g["face"]), pct(g["face"]), sum(g["broken"]),
            err[len(err) // 2] if err else float("nan"), p90, wrong, {"O": "open", "N": "not yawning"}[one], pct(g[one]), len(g[one]),
            {"C": "closed", "Y": "yawning"}[two], pct(g[two]), len(g[two])))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
