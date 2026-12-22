"""Feature 008 bench: turns public face pictures into what the board's camera would show, for a build with
CONFIG_BRINGUP_DETECT_INJECT (tools/serial_scenario.py sends them, INJECT step). No picture of the user.

Pictures: MichalMlodawski/closed-open-eyes (generated faces, ODC-BY, eyes labelled open or closed; only those with
Image_id % 10 == 1, the test part that no eye model was trained on) and c3rl/yawning-people (generated, MIT; the
test part of train_yawn.py). Both are already on the PC from the trainings.

Each picture is placed in a scene as the sensor sees it after its 2 x 2 binning (1024 x 768), with lens blur, light
level and noise, then cut and scaled like the sensor does: "wide" = whole field, "near" = the 1.6 x window of
components/view_frame around the face. So both views show the same moment, as in the board's face zoom.

Output: <out>.bin (INJSET1, count, width, height, then id, flags, crc32, RGB565 big-endian pixels per picture) and
<out>.json (id -> label, view, light, eye distance, eye positions). Run with a Python that has numpy, opencv-python
and pyarrow, from the repository root:
  python tools/make_inject_set.py --out build/board-run/inj/set1"""
import argparse
import glob
import hashlib
import json
import os
import struct
import zlib
from multiprocessing import get_context

import cv2
import numpy as np

COE = "build/eye-train/data/hf/datasets--MichalMlodawski--closed-open-eyes/snapshots/*/data"
YAWN = "build/yawn-train/hf_images/images"
YUNET = "build/yawn-train/face_detection_yunet_2023mar.onnx"
W, H, S = 320, 240, 3.2  # picture size, sensor pixels (after binning) per picture pixel in the whole field
ZOOM, BELOW_EYES = 1.6, 0.9  # components/view_frame
# test pictures with glasses (no sunglasses), found by looking at all 1200
GLASSES = {4291, 5251, 11321, 13341, 13371, 17661, 23911, 23951, 23971, 26021, 30201, 30251, 31311, 35541, 42931,
           42981, 46051, 55591, 56671, 58721, 72431, 74591, 75681, 77701, 78831, 80931, 80981, 81941, 83021, 83041,
           85121, 86141, 88231, 90401, 91431, 92501, 92551, 92571, 93501, 94611, 97791, 98821, 100431, 101421,
           101491, 103311, 103371, 104221, 104231, 104261, 105291, 108081, 109081, 110011, 110071, 116731, 120601,
           121551, 122541, 122551, 124441, 124461}
SUNGLASSES = {15521, 32331, 36631, 39751, 49291, 106151, 107131, 116741}


def eye_rows():
    import pyarrow.parquet as pq
    for f in sorted(glob.glob(glob.glob(COE)[0] + "/*.parquet")):
        meta = pq.read_table(f, columns=["Image_id", "Label", "Left_eye_react", "Right_eye_react"]).to_pylist()
        keep = [i for i, r in enumerate(meta) if r["Image_id"] % 10 == 1 and r["Image_id"] not in SUNGLASSES
                and len(r["Left_eye_react"] or []) == 4 and len(r["Right_eye_react"] or []) == 4]
        if keep:
            yield f, keep, meta


def yawn_files(n):
    out = []
    for folder, lab in (("yawning", "Y"), ("notyawning", "N")):
        fs = [f for f in sorted(glob.glob(os.path.join(YAWN, folder, "*")))
              if int(hashlib.md5(os.path.splitext(os.path.basename(f))[0].encode()).hexdigest(), 16) % 100 < 15]
        out += [(f, lab) for f in fs[:n]]
    return out


def scene(img, eyes, d_wide, light, rng):
    """the picture as the binned sensor sees it: 1024 x 768 x 3, float; returns it with the eyes' places"""
    sw, sh = int(W * S), int(H * S)
    e = np.array(eyes, np.float32)
    mid, dist = e.mean(0), float(np.linalg.norm(e[1] - e[0]))
    k = d_wide * S / dist
    at = np.array([W * S * 0.5 + rng.uniform(-25, 25) * S, 85 * S + rng.uniform(-15, 15) * S], np.float32)
    M = np.array([[k, 0, at[0] - k * mid[0]], [0, k, at[1] - k * mid[1]]], np.float32)
    # surroundings: the picture itself, upside down and blurred until no face is left in it
    back = cv2.GaussianBlur(cv2.resize(cv2.flip(img, 0), (sw // 8, sh // 8), interpolation=cv2.INTER_AREA), (0, 0), 8)
    back = cv2.resize(back, (sw, sh), interpolation=cv2.INTER_LINEAR).astype(np.float32)
    if k < 0.9:  # no aliasing when the picture gets smaller
        img = cv2.GaussianBlur(img, (0, 0), 0.45 / k)
    fore = cv2.warpAffine(img, M, (sw, sh), flags=cv2.INTER_LINEAR, borderMode=cv2.BORDER_REPLICATE).astype(np.float32)
    ih, iw = img.shape[:2]
    m = np.zeros((ih, iw), np.float32)
    b = max(2, int(20 / k))
    m[b:-b, b:-b] = 1
    mask = cv2.GaussianBlur(cv2.warpAffine(m, M / 4, (sw // 4, sh // 4)), (0, 0), 3)
    mask = cv2.resize(mask, (sw, sh), interpolation=cv2.INTER_LINEAR)[..., None]
    out = cv2.GaussianBlur(fore * mask + back * (1 - mask), (0, 0), 1.2)  # lens
    # light: the face at the given mean grey, and the noise that goes with it
    x0, y0, x1, y1 = [int(v) for v in (at[0] - d_wide * S, at[1] - 0.6 * d_wide * S, at[0] + d_wide * S, at[1] + 1.4 * d_wide * S)]
    face = out[max(0, y0):y1, max(0, x0):x1]
    out = out * ({"normal": 105.0, "dark": 45.0}[light] / max(20.0, float(face.mean())))
    out = np.clip(out, 0, 235) + {"normal": 6.0, "dark": 11.0}[light] * rng.standard_normal(out.shape, dtype=np.float32)
    return np.clip(out, 0, 255), (e @ M[:, :2].T) + M[:, 2]


def views(sc, eyes, d_wide):
    """the two pictures the camera would send of this scene, with the eye places in each"""
    wide = cv2.resize(sc, (W, H), interpolation=cv2.INTER_AREA)
    yield "wide", wide, eyes / S
    w, h = W / ZOOM, H / ZOOM
    x, y = eyes.mean(0) / S
    x0 = min(max(x - w / 2, 0), W - w)
    y0 = min(max(y + BELOW_EYES * d_wide - h / 2, 0), H - h)
    a, b = int(round(x0 * S)), int(round(y0 * S))
    near = cv2.resize(sc[b:b + int(h * S), a:a + int(w * S)], (W, H), interpolation=cv2.INTER_AREA)
    yield "near", near, (eyes - np.array([a, b], np.float32)) / S * ZOOM


def rgb565be(bgr):
    p = np.clip(bgr + 0.5, 0, 255).astype(np.uint16)
    v = ((p[..., 2] >> 3) << 11) | ((p[..., 1] >> 2) << 5) | (p[..., 0] >> 3)
    return v.astype(">u2").tobytes()


def render(job):
    img, eyes, d, light, seed = job
    cv2.setNumThreads(1)
    sc, at = scene(img, eyes, d, light, np.random.default_rng(seed))
    return [(view, rgb565be(pic), np.round(e, 1).tolist()) for view, pic, e in views(sc, at, d)]


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", required=True)
    ap.add_argument("--eyes", type=int, default=120, help="pictures without glasses per label")
    ap.add_argument("--yawns", type=int, default=60, help="pictures per label")
    ap.add_argument("--conditions", default="27:normal,27:dark,20:normal", help="eye distance in the wide view : light")
    ap.add_argument("--repeat", type=int, default=3, help="analyses per picture (3: as while tracking)")
    ap.add_argument("--preview", action="store_true", help="also writes <out>.jpg with a few pictures")
    a = ap.parse_args()
    rng = np.random.default_rng(1)
    cond = [(float(c.split(":")[0]), c.split(":")[1]) for c in a.conditions.split(",")]
    items = []  # label, glasses, source, image bytes or path, eyes
    rows = {"O": [], "C": []}
    import pyarrow.parquet as pq
    for f, keep, meta in eye_rows():
        for i in keep:
            r = meta[i]
            c = [[b[0] + b[2] / 2, b[1] + b[3] / 2] for b in (r["Left_eye_react"], r["Right_eye_react"])]
            c.sort()  # image-left eye first
            if c[1][0] - c[0][0] >= 24:
                rows["C" if r["Label"].startswith("closed") else "O"].append((f, i, r["Image_id"], c))
    pick = []
    for lab, rs in rows.items():
        plain = [r for r in rs if r[2] not in GLASSES]
        pick += [(lab, 1) + r for r in rs if r[2] in GLASSES]
        pick += [(lab, 0) + plain[j] for j in np.linspace(0, len(plain) - 1, a.eyes).astype(int)]
    pick.sort(key=lambda p: (p[2], p[3]))
    last = None
    for lab, g, f, i, ident, c in pick:
        if f != last:
            tab, last = pq.read_table(f, columns=["Image_data"]).to_pylist(), f
        items.append((lab, g, "coe-%d" % ident, cv2.imdecode(np.frombuffer(tab[i]["Image_data"]["file"], np.uint8), 1), c))
    det = cv2.FaceDetectorYN.create(YUNET, "", (320, 320), 0.6)
    for f, lab in yawn_files(a.yawns):
        img = cv2.imread(f)
        det.setInputSize((img.shape[1], img.shape[0]))
        faces = det.detect(img)[1]
        if faces is None:
            continue
        b = max(faces, key=lambda v: v[2] * v[3])
        items.append((lab, 0, "yawn-" + os.path.basename(f)[:8], img, sorted([[b[4], b[5]], [b[6], b[7]]])))
    jobs = [(it, d, l) for it in items for d, l in (cond if it[0] in "OC" else cond[:1])]
    order = rng.permutation(len(jobs))  # a run that is cut short is still balanced
    info, prev = {}, []
    with open(a.out + ".bin", "wb") as f:
        f.write(b"INJSET1\n" + struct.pack("<III", 2 * len(jobs), W, H))
        n = 0
        todo = ((jobs[j][0][3], jobs[j][0][4], jobs[j][1], jobs[j][2], 1000 + int(j)) for j in order)
        with get_context("spawn").Pool() as pool:  # not fork: OpenCV has threads by now
            for j, done in zip(order, pool.imap(render, todo, chunksize=4)):
                (lab, g, src, _, _), d, light = jobs[j]
                for view, px, at in done:
                    f.write(struct.pack("<III", n, 0x100 | a.repeat, zlib.crc32(px)) + px)
                    info[n] = {"label": lab, "glasses": g, "src": src, "view": view, "light": light, "d": d, "eyes": at}
                    n += 1
                    if len(prev) < 48:
                        v = np.frombuffer(px, ">u2").reshape(H, W).astype(np.uint16)
                        prev.append(np.dstack([(v & 31) << 3, ((v >> 5) & 63) << 2, (v >> 11) << 3]).astype(np.uint8))
    json.dump(info, open(a.out + ".json", "w"))
    if a.preview:
        cv2.imwrite(a.out + ".jpg", np.vstack([np.hstack(prev[k:k + 8]) for k in range(0, len(prev) // 8 * 8, 8)]))
    from collections import Counter
    print("pictures %d (%.0f MB)" % (n, n * W * H * 2 / 1e6), Counter((v["label"], v["glasses"]) for v in info.values()))


if __name__ == "__main__":
    main()
