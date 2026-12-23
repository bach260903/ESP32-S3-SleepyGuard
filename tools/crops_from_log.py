"""D-024: turn labelled capture logs (EVAL_CROP lines) into training arrays, on the user's PC only.

The capture build (CONFIG_BRINGUP_DETECT_EVAL_CAPTURE) sends 48x48 grey crops of both eyes and the mouth
with the label of the current step. Labels: O eyes open and mouth closed, C eyes closed, Y mouth held wide
open (yawn), T talking, S smiling. Eye crops: O/T/S open (0), C closed (1), Y not used (eyes squint while
yawning). Mouth crops: Y yawn (1), O/C/T/S not a yawn (0).

Writes one .npz per log into --out (default build/board-crops): eye_x (N,48,48) uint8, eye_y, eye_lab,
eye_part (0 image-left eye, 1 right), eye_t (ms), eye_step (index into steps), eye_p (p(closed) of that eye
that the model on the board gave for the same frame, -1 unknown), eye_d (eye distance in px), eye_em (eye
line to mouth line along the face, in eye distances; grows when the head turns), steps (texts of the
steps), mouth_x, mouth_y, mouth_lab, mouth_t, run. The logs and the .npz files hold face crops: they stay under build/ (not
in Git) and are deleted after training.

Usage: python tools/crops_from_log.py build/board-run/cap-*.log [--out build/board-crops] [--preview]
"""

import argparse
import base64
import math
import re
import sys
from pathlib import Path

import numpy as np

N = 48
LINE = re.compile(r"EVAL_CROP t=(\d+) lab=(\w) part=([LRM]) n=(\d+) d=([\d.]+) b64=([A-Za-z0-9+/=]+)")
CUE = re.compile(r'EVAL_CUE label=\w t=(\d+) .*?text="([^"]*)"')
FRAME = re.compile(r"EVAL_FRAME t=(\d+) lab=\w face=1 eye_ok=1 p=[\d.]+ pl=([\d.]+) pr=([\d.]+)")
POSE = re.compile(r" d=([\d.]+) .*?mou=(-?[\d.]+) .*?yaw=(-?[\d.]+) .*?roll=(-?[\d.]+)")
EYE_LABEL = {"O": 0, "T": 0, "S": 0, "C": 1}
MOUTH_LABEL = {"Y": 1, "O": 0, "C": 0, "T": 0, "S": 0}


def parse(path):
    eyes, mouths, bad = [], [], 0
    cues, frames = [], {}
    with open(path, encoding="utf-8", errors="replace") as f:
        for line in f:
            if c := CUE.search(line):
                cues.append((int(c[1]), c[2]))
                continue
            if fr := FRAME.search(line):
                q = POSE.search(line)
                d, em, yaw = (float(q[1]), float(q[2]) / math.cos(math.radians(float(q[4]))), float(q[3])) if q \
                    else (0.0, 0.0, math.nan)
                frames[int(fr[1])] = (float(fr[2]), float(fr[3]), d, em, yaw)
                continue
            m = LINE.search(line)
            if not m:
                continue
            t, lab, part, n, _d, b64 = m.groups()
            try:
                px = np.frombuffer(base64.b64decode(b64, validate=True), dtype=np.uint8)
            except ValueError:
                bad += 1
                continue
            if int(n) != N or px.size != N * N:
                bad += 1  # a line cut short by the serial port
                continue
            img = px.reshape(N, N)
            if part == "M":
                if lab in MOUTH_LABEL:
                    mouths.append((img, MOUTH_LABEL[lab], lab, int(t)))
            elif lab in EYE_LABEL:
                eyes.append((img, EYE_LABEL[lab], lab, 0 if part == "L" else 1, int(t)))
    return eyes, mouths, bad, cues, frames


def step_of(t, cues):
    """index of the step running at t, -1 before the first"""
    return sum(1 for c in cues if c[0] <= t) - 1


def frame_value(t, i, frames, missing):
    """i: 0 p of the left eye, 1 of the right, 2 eye distance, 3 eye line to mouth line, 4 yaw (how far the head turns)"""
    for dt in (0, 1, -1, 2, -2):
        if t + dt in frames:
            return frames[t + dt][i]
    return missing


def to_npz(path, out_dir):
    eyes, mouths, bad, cues, frames = parse(path)
    out_dir.mkdir(parents=True, exist_ok=True)
    dst = out_dir / (Path(path).stem + ".npz")

    def arr(rows, i, dtype):
        return np.array([r[i] for r in rows], dtype=dtype)

    np.savez_compressed(
        dst,
        eye_x=np.stack([r[0] for r in eyes]) if eyes else np.zeros((0, N, N), np.uint8),
        eye_y=arr(eyes, 1, np.int8), eye_lab=arr(eyes, 2, "U1"), eye_part=arr(eyes, 3, np.int8),
        eye_t=arr(eyes, 4, np.int64),
        eye_step=np.array([step_of(r[4], cues) for r in eyes], np.int16),
        eye_p=np.array([frame_value(r[4], r[3], frames, -1.0) for r in eyes], np.float32),
        eye_d=np.array([frame_value(r[4], 2, frames, 0.0) for r in eyes], np.float32),
        eye_em=np.array([frame_value(r[4], 3, frames, 0.0) for r in eyes], np.float32),
        eye_yaw=np.array([frame_value(r[4], 4, frames, math.nan) for r in eyes], np.float32),
        steps=np.array([c[1] for c in cues] or [""]),
        mouth_x=np.stack([r[0] for r in mouths]) if mouths else np.zeros((0, N, N), np.uint8),
        mouth_y=arr(mouths, 1, np.int8), mouth_lab=arr(mouths, 2, "U1"), mouth_t=arr(mouths, 3, np.int64),
        run=np.array(Path(path).stem))
    return dst, eyes, mouths, bad


def preview(dst, eyes, mouths):
    """Grid for the user to check that the crops sit on the eyes and the mouth (stays on the PC)."""
    import cv2
    rows = []
    for group in ([e for e in eyes if e[1] == 0][:16], [e for e in eyes if e[1] == 1][:16],
                  [m for m in mouths if m[1] == 0][:16], [m for m in mouths if m[1] == 1][:16]):
        tiles = [g[0] for g in group] + [np.zeros((N, N), np.uint8)] * (16 - len(group))
        rows.append(np.hstack(tiles))
    cv2.imwrite(str(dst.with_suffix(".png")), cv2.resize(np.vstack(rows), None, fx=2, fy=2,
                                                       interpolation=cv2.INTER_NEAREST))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("logs", nargs="+")
    ap.add_argument("--out", default="build/board-crops", type=Path)
    ap.add_argument("--preview", action="store_true", help="also write a PNG grid next to each .npz")
    a = ap.parse_args()
    total = 0
    for log in a.logs:
        dst, eyes, mouths, bad = to_npz(log, a.out)
        n_closed = sum(e[1] for e in eyes)
        n_yawn = sum(m[1] for m in mouths)
        print(f"{dst}: eyes {len(eyes)} (closed {n_closed}, open {len(eyes) - n_closed}), "
              f"mouth {len(mouths)} (yawn {n_yawn}, other {len(mouths) - n_yawn}), cut lines {bad}")
        if a.preview:
            preview(dst, eyes, mouths)
        total += len(eyes) + len(mouths)
    return 0 if total else 1


if __name__ == "__main__":
    sys.exit(main())
