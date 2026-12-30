"""Feature 006: build the labelled mouth crops for train_yawn.py (runs in its own Python environment, because
the lip measurement needs MediaPipe 0.10.21, the last versions with the Face Mesh "solutions" API, and
that needs an older numpy than the training environment).

Writes <out>/crops/<source>.npz, one per source, with x (N,48,48) uint8 grey crops, y (1 yawn, 0 not),
group (person or picture id, for the split), kind and mar (measured lip opening). An existing file is kept
(delete it to rebuild). Sources, all public:
  * yawdd: YawDD videos (CC BY 4.0, IEEE DataPort, free login) under <out>/yawdd/, optional but the best
    data: real drivers. Mirror-camera videos are named ...-Normal / -Talking / -Yawning. Per frame: in
    yawning videos MAR >= 0.55 is a yawn, MAR <= 0.25 not; in the others MAR < 0.45 is "not".
  * hf: c3rl/yawning-people (MIT, Hugging Face, images/yawning and images/notyawning, generated faces).
    Kept only where the folder label and the measured opening agree.
  * coe: MichalMlodawski/closed-open-eyes (ODC-BY, generated faces), the files that the eye training
    already downloaded: only "not yawning" (MAR <= 0.35); hardly any mouth is wide open there.
MAR = inner-lip distance / inner-mouth width (Face Mesh points 13-14 and 78-308). Faces and 5 keypoints
come from OpenCV YuNet (MIT). The crop is the firmware's mouth crop (components/face_eye/crop_gray.hpp),
stored 1.5 x wider so that the training can zoom and shift."""
import argparse
import glob
import hashlib
import math
import os
import random
import re
import sys
import time
import urllib.request
from concurrent.futures import ThreadPoolExecutor

import cv2
import numpy as np

BASE = 48            # stored crops cover MARGIN x the device crop; augmentation zooms / shifts inside
MARGIN = 1.5
MOUTH_DOWN = 0.25    # crop centre below the mouth corners, in eye distances (same as the firmware)
MOUTH_SIDE = 1.3     # crop side, in eye distances (same as the firmware)
YUNET_URL = ("https://media.githubusercontent.com/media/opencv/opencv_zoo/main/models/face_detection_yunet/"
             "face_detection_yunet_2023mar.onnx")
YUNET_SHA = "8f2383e4dd3cfbb4553ea8718107fc0423210dc964f9f4280604804ed2552fa4"
HF_REPO = "c3rl/yawning-people"


def log(*a):
    print(time.strftime("%H:%M:%S"), *a, flush=True)


class Landmarks:
    """YuNet 5 points in the firmware order (image-left eye first) plus the MediaPipe lip opening (MAR)."""

    def __init__(self, out):
        p = os.path.join(out, "face_detection_yunet_2023mar.onnx")
        if not os.path.exists(p):
            log("downloading", YUNET_URL)
            with urllib.request.urlopen(YUNET_URL, timeout=120) as r:
                data = r.read()
            if hashlib.sha256(data).hexdigest() != YUNET_SHA:
                raise RuntimeError("YuNet download damaged")
            with open(p, "wb") as f:
                f.write(data)
        self.det = cv2.FaceDetectorYN.create(p, "", (320, 320), 0.7, 0.3, 5000)
        import mediapipe as mp
        self.mesh = mp.solutions.face_mesh.FaceMesh(static_image_mode=True, max_num_faces=1,
                                                    refine_landmarks=False, min_detection_confidence=0.5)

    def points(self, bgr):
        h, w = bgr.shape[:2]
        self.det.setInputSize((w, h))
        _, faces = self.det.detect(bgr)
        if faces is None or len(faces) == 0:
            return None
        f = max(faces, key=lambda r: r[2] * r[3])
        p = f[4:14].reshape(5, 2)  # YuNet: eye0 (image-left), eye1, nose, mouth0 (image-left), mouth1
        return {"le": p[0], "re": p[1], "nose": p[2], "lm": p[3], "rm": p[4]}

    def mar(self, bgr):
        r = self.mesh.process(cv2.cvtColor(bgr, cv2.COLOR_BGR2RGB))
        if not r.multi_face_landmarks:
            return None
        lm = r.multi_face_landmarks[0].landmark
        h, w = bgr.shape[:2]
        pt = lambda i: np.array([lm[i].x * w, lm[i].y * h])
        width = np.linalg.norm(pt(78) - pt(308))
        return float(np.linalg.norm(pt(13) - pt(14)) / width) if width > 1 else None

    def crop_and_mar(self, bgr):
        """(48x48 crop, MAR) or None when no face or no lips were found"""
        if max(bgr.shape[:2]) > 640:  # generated pictures are up to 1024 px: same result, much faster
            k = 640.0 / max(bgr.shape[:2])
            bgr = cv2.resize(bgr, None, fx=k, fy=k, interpolation=cv2.INTER_AREA)
        pts = self.points(bgr)
        if pts is None:
            return None
        m = self.mar(bgr)
        if m is None:
            return None
        c = mouth_crop(luma565(bgr), pts)
        return None if c is None else (c, m)


def luma565(bgr):
    """grey value the firmware computes from RGB565: (77 r + 150 g + 29 b) >> 8 on 5/6/5-bit colours"""
    b = (bgr[:, :, 0].astype(np.int32) >> 3) << 3
    g = (bgr[:, :, 1].astype(np.int32) >> 2) << 2
    r = (bgr[:, :, 2].astype(np.int32) >> 3) << 3
    return ((77 * r + 150 * g + 29 * b) >> 8).astype(np.float32)


def mouth_crop(grey, pts, n=BASE, margin=MARGIN):
    """n x n crop around the firmware's mouth crop, `margin` times wider, bilinear like the firmware"""
    le, re_ = pts["le"], pts["re"]
    dx, dy = float(re_[0] - le[0]), float(re_[1] - le[1])
    d = math.hypot(dx, dy)
    if d < 8:
        return None
    a = math.atan2(dy, dx)
    ca, sa = math.cos(a), math.sin(a)
    mx, my = (pts["lm"][0] + pts["rm"][0]) / 2, (pts["lm"][1] + pts["rm"][1]) / 2
    cx, cy = mx - sa * MOUTH_DOWN * d, my + ca * MOUTH_DOWN * d  # "down" along the face
    side = MOUTH_SIDE * d * margin
    if side / n > 1.5:  # shrinking a lot: average first, a small camera face has no such fine detail
        k = int(side / n)
        grey = cv2.blur(grey, (k, k))
    u = (np.arange(n) + 0.5) * side / n - side / 2
    du, dv = np.meshgrid(u, u)
    sx = (cx + du * ca - dv * sa - 0.5).astype(np.float32)
    sy = (cy + du * sa + dv * ca - 0.5).astype(np.float32)
    return np.clip(cv2.remap(grey, sx, sy, cv2.INTER_LINEAR, borderMode=cv2.BORDER_REPLICATE) + 0.5, 0, 255).astype(np.uint8)


def save(path, rows):
    """rows: list of (crop, y, group, kind, mar)"""
    n = len(rows)
    np.savez_compressed(path, x=np.stack([r[0] for r in rows]) if n else np.zeros((0, BASE, BASE), np.uint8),
                        y=np.array([r[1] for r in rows], np.int64), group=np.array([str(r[2]) for r in rows]),
                        kind=np.array([r[3] for r in rows]), mar=np.array([r[4] for r in rows], np.float32))
    log(os.path.basename(path), "crops", n, "yawn", int(sum(r[1] for r in rows)))


def do_yawdd(out, lm, every, max_per_video):
    vids = [p for p in glob.glob(os.path.join(out, "yawdd", "**", "*"), recursive=True)
            if p.lower().endswith((".avi", ".mp4", ".mov", ".mkv"))]
    log("YawDD videos found:", len(vids))
    rows = []
    for v in sorted(vids):
        name = os.path.basename(v)
        kind = "yawn" if re.search(r"yawn", name, re.I) else "talk" if re.search(r"talk|sing", name, re.I) else \
            "normal" if re.search(r"normal", name, re.I) else None
        if kind is None:
            continue  # dash-camera videos mix everything: no label
        m = re.match(r"(\d+)", name)
        person = ("F" if re.search(r"female", v, re.I) else "M") + (m.group(1) if m else name)
        cap = cv2.VideoCapture(v)
        i = kept = 0
        while kept < max_per_video:
            ok, frame = cap.read()
            if not ok:
                break
            i += 1
            if i % every:
                continue
            r = lm.crop_and_mar(frame)
            if r is None:
                continue
            c, mar = r
            if kind == "yawn":
                y = 1 if mar >= 0.55 else 0 if mar <= 0.25 else None
            else:
                y = 0 if mar < 0.45 else None
            if y is not None:
                rows.append((c, y, person, kind, mar))
                kept += 1
        cap.release()
        log("YawDD", name, kind, "frames kept", kept)
    return rows


def pick_hf_files(names, n_yawn, n_not, seed=0):
    """[(file, label)]: a fixed random choice from images/yawning and images/notyawning"""
    pics = [f for f in names if f.lower().endswith((".png", ".jpg", ".jpeg", ".webp"))]
    folder = lambda f: f.replace("\\", "/").split("/")[-2].lower() if "/" in f else ""
    yes = sorted(f for f in pics if folder(f) == "yawning")
    no = sorted(f for f in pics if folder(f) == "notyawning")
    rng = random.Random(seed)
    rng.shuffle(yes)
    rng.shuffle(no)
    return [(f, 1) for f in yes[:n_yawn]] + [(f, 0) for f in no[:n_not]], len(yes), len(no)


def do_hf(out, lm, n_yawn, n_not):
    from huggingface_hub import HfApi, hf_hub_download
    names = HfApi().list_repo_files(HF_REPO, repo_type="dataset")
    files, ny, nn = pick_hf_files(names, n_yawn, n_not)
    log("HF pictures: yawning %d, notyawning %d; using %d" % (ny, nn, len(files)))
    if ny == 0 or nn == 0:
        raise RuntimeError("unexpected folders in %s: %s" % (HF_REPO, names[:5]))
    local = os.path.join(out, "hf_images")

    def get(item):
        f, y = item
        for attempt in range(6):
            try:
                return hf_hub_download(HF_REPO, f, repo_type="dataset", local_dir=local), y
            except Exception as e:  # network, or the anonymous request limit (429): wait and try again
                err = e
                time.sleep(5 * (attempt + 1) ** 2)
        log("HF download failed, skipped:", f, str(err)[:120])
        return None, y

    rows, drop = [], {"noface": 0, "disagree": 0, "failed": 0}
    with ThreadPoolExecutor(8) as ex:
        for k, (p, y) in enumerate(ex.map(get, files), 1):
            frame = cv2.imdecode(np.fromfile(p, np.uint8), cv2.IMREAD_COLOR) if p else None
            if frame is None:
                drop["failed"] += 1
            else:
                r = lm.crop_and_mar(frame)
                if r is None:
                    drop["noface"] += 1
                elif (y == 1 and r[1] < 0.5) or (y == 0 and r[1] > 0.35):
                    drop["disagree"] += 1  # label from the generation prompt, the picture disagrees
                else:
                    rows.append((r[0], y, os.path.splitext(os.path.basename(p))[0], "hf", r[1]))
            if k % 200 == 0:
                log("HF %d/%d kept %d dropped %s" % (k, len(files), len(rows), drop))
    if len(files) and drop["failed"] > 0.3 * len(files):
        raise RuntimeError("too many HF downloads failed: run again later")
    return rows


def do_coe(folder, lm):
    import pyarrow.parquet as pq
    files = sorted(glob.glob(os.path.join(folder, "**", "*.parquet"), recursive=True))
    log("closed-open-eyes files on this PC:", len(files))
    rows = []
    for k, f in enumerate(files, 1):
        for r in pq.read_table(f, columns=["Image_id", "Image_data"]).to_pylist():
            im = r["Image_data"]
            raw = im.get("file") or im.get("bytes")
            frame = cv2.imdecode(np.frombuffer(raw, np.uint8), cv2.IMREAD_COLOR) if raw else None
            c = lm.crop_and_mar(frame) if frame is not None else None
            if c is not None and c[1] <= 0.35:
                rows.append((c[0], 0, r["Image_id"], "coe", c[1]))
        if k % 20 == 0:
            log("coe files %d/%d kept %d" % (k, len(files), len(rows)))
    return rows


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", required=True)
    ap.add_argument("--coe", default="", help="folder with the closed-open-eyes parquet files")
    ap.add_argument("--every", type=int, default=3, help="use every n-th video frame")
    ap.add_argument("--per-video", type=int, default=400)
    ap.add_argument("--hf-yawn", type=int, default=2500)
    ap.add_argument("--hf-not", type=int, default=1000)
    a = ap.parse_args()
    try:
        import truststore
        truststore.inject_into_ssl()
    except Exception as e:
        log("truststore not used:", e)
    crops = os.path.join(a.out, "crops")
    os.makedirs(crops, exist_ok=True)
    lm = None
    have_yawdd = glob.glob(os.path.join(a.out, "yawdd", "**", "*.*"), recursive=True)
    jobs = [("hf", lambda: do_hf(a.out, lm, a.hf_yawn, a.hf_not))]
    if a.coe and os.path.isdir(a.coe):
        jobs.append(("coe", lambda: do_coe(a.coe, lm)))
    if have_yawdd:
        jobs.append(("yawdd", lambda: do_yawdd(a.out, lm, a.every, a.per_video)))
    else:
        log("no YawDD videos under", os.path.join(a.out, "yawdd"), "- going on without them")
    bad = 0
    for name, fn in jobs:
        path = os.path.join(crops, name + ".npz")
        if os.path.exists(path):
            log("have", path)
            continue
        if lm is None:
            lm = Landmarks(a.out)
        try:
            rows = fn()
            if rows:
                save(path, rows)
            else:
                log("nothing usable from", name)
        except Exception as e:
            bad += 1
            log("FAILED source %s: %r" % (name, e))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
