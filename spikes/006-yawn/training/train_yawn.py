"""Train a small yawn CNN for the ESP32-S3 (feature 006) and export it as .espdl (esp-ppq, int8).

Input of the model: 1 x 32 x 32 grey crop of the mouth region, made exactly like the firmware does it
(components/face_eye/mouth_cnn.cpp): from the 5 face keypoints, eye distance d, eye-line angle a,
centre = middle of the mouth corners moved 0.25 d down (along the face), side = 1.3 d, rotated by a,
luma of RGB565. Output: one logit, sigmoid = probability "yawning (mouth wide open)".

Data (public, read by this script):
  * YawDD (CC BY 4.0, IEEE DataPort, free login): put the extracted videos under <out>/yawdd/ . Mirror
    camera videos are named ...-Normal / -Talking / -Yawning. Frames are labelled per frame with the
    inner-lip opening from MediaPipe Face Mesh: in yawning videos MAR >= 0.55 is a yawn, MAR <= 0.25 not;
    in normal and talking videos MAR < 0.45 is "not yawning" (talking is the hard negative), the rest
    is left out. Videos are split by person.
  * c3rl/yawning-people (MIT, synthetic faces, Hugging Face), only when its label and the measured lip
    opening agree; at most 25 % of the training set, never in validation or test.
Faces and 5 keypoints come from OpenCV YuNet (MIT). Nothing from here goes into the firmware but the
model and 4 test vectors."""
import argparse
import glob
import hashlib
import json
import math
import os
import random
import re
import sys
import time
import urllib.request

import numpy as np

NET = 32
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


def download(url, path):
    if os.path.exists(path):
        return path
    tmp = path + ".part"
    log("downloading", url)
    with urllib.request.urlopen(url, timeout=120) as r, open(tmp, "wb") as f:
        while True:
            b = r.read(1 << 20)
            if not b:
                break
            f.write(b)
    os.replace(tmp, path)
    return path


class Landmarks:
    """YuNet 5 points in the firmware order (image-left eye, image-left mouth corner, nose, image-right eye,
    image-right mouth corner) plus the MediaPipe inner-lip opening (MAR)."""

    def __init__(self, out):
        import cv2
        p = download(YUNET_URL, os.path.join(out, "face_detection_yunet_2023mar.onnx"))
        h = hashlib.sha256(open(p, "rb").read()).hexdigest()
        if h != YUNET_SHA:
            os.remove(p)
            raise RuntimeError("YuNet download damaged (sha256 %s)" % h)
        self.det = cv2.FaceDetectorYN.create(p, "", (320, 320), 0.7, 0.3, 5000)
        import mediapipe as mp
        self.mesh = mp.solutions.face_mesh.FaceMesh(static_image_mode=True, max_num_faces=1, refine_landmarks=False,
                                                    min_detection_confidence=0.5)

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
        import cv2
        r = self.mesh.process(cv2.cvtColor(bgr, cv2.COLOR_BGR2RGB))
        if not r.multi_face_landmarks:
            return None
        lm = r.multi_face_landmarks[0].landmark
        h, w = bgr.shape[:2]
        P = lambda i: np.array([lm[i].x * w, lm[i].y * h])
        width = np.linalg.norm(P(78) - P(308))
        return float(np.linalg.norm(P(13) - P(14)) / width) if width > 1 else None


def luma565(bgr):
    """grey value the firmware computes from RGB565: (77 r + 150 g + 29 b) >> 8 on 5/6/5-bit colours"""
    b = (bgr[:, :, 0].astype(np.int32) >> 3) << 3
    g = (bgr[:, :, 1].astype(np.int32) >> 2) << 2
    r = (bgr[:, :, 2].astype(np.int32) >> 3) << 3
    return ((77 * r + 150 * g + 29 * b) >> 8).astype(np.float32)


def mouth_crop(grey, pts, n=BASE, margin=MARGIN):
    """n x n crop around the firmware's mouth crop, `margin` times wider, bilinear like the firmware"""
    import cv2
    le, re_ = pts["le"], pts["re"]
    dx, dy = re_[0] - le[0], re_[1] - le[1]
    d = math.hypot(dx, dy)
    if d < 8:
        return None
    a = math.atan2(dy, dx)
    ca, sa = math.cos(a), math.sin(a)
    mx, my = (pts["lm"][0] + pts["rm"][0]) / 2, (pts["lm"][1] + pts["rm"][1]) / 2
    cx, cy = mx - sa * MOUTH_DOWN * d, my + ca * MOUTH_DOWN * d  # "down" along the face
    side = MOUTH_SIDE * d * margin
    step = side / n
    u = (np.arange(n) + 0.5) * step - side / 2
    du, dv = np.meshgrid(u, u)
    sx = (cx + du * ca - dv * sa - 0.5).astype(np.float32)
    sy = (cy + du * sa + dv * ca - 0.5).astype(np.float32)
    return cv2.remap(grey, sx, sy, cv2.INTER_LINEAR, borderMode=cv2.BORDER_REPLICATE)


# ----------------------------------------------------------------------------- data
def load_yawdd(out, lm, every, max_per_video):
    root = os.path.join(out, "yawdd")
    vids = [p for p in glob.glob(os.path.join(root, "**", "*"), recursive=True)
            if p.lower().endswith((".avi", ".mp4", ".mov", ".mkv"))]
    log("YawDD videos found:", len(vids))
    xs, ys, subj, kinds = [], [], [], []
    import cv2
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
            pts = lm.points(frame)
            if pts is None:
                continue
            mar = lm.mar(frame)
            if mar is None:
                continue
            if kind == "yawn":
                label = 1 if mar >= 0.55 else 0 if mar <= 0.25 else None
            else:
                label = 0 if mar < 0.45 else None
            if label is None:
                continue
            c = mouth_crop(luma565(frame), pts)
            if c is None:
                continue
            xs.append(c.astype(np.uint8))
            ys.append(label)
            subj.append(person)
            kinds.append(kind)
            kept += 1
        cap.release()
        log("YawDD", name, kind, "frames kept", kept)
    return np.array(xs), np.array(ys, np.int64), np.array(subj), np.array(kinds)


def load_hf(out, lm, max_images):
    try:
        from huggingface_hub import HfApi, hf_hub_download
        import pyarrow.parquet as pq
    except Exception as e:
        log("HF not available:", e)
        return None
    import cv2
    files = sorted(f for f in HfApi().list_repo_files(HF_REPO, repo_type="dataset") if f.endswith(".parquet"))
    log("HF parquet files:", len(files))
    xs, ys = [], []
    for f in files:
        if len(xs) >= max_images:
            break
        p = hf_hub_download(HF_REPO, f, repo_type="dataset", cache_dir=os.path.join(out, "hf"))
        t = pq.read_table(p).to_pandas()
        img_col = next(c for c in t.columns if "image" in c.lower())
        lab_col = next(c for c in t.columns if "label" in c.lower())
        names = None
        try:  # class names of an imagefolder ClassLabel
            meta = pq.read_schema(p).metadata or {}
            info = json.loads(meta.get(b"huggingface", b"{}"))
            names = info["info"]["features"][lab_col]["names"]
        except Exception:
            pass
        for _, row in t.iterrows():
            if len(xs) >= max_images:
                break
            lab = row[lab_col]
            lab = names[lab] if names and isinstance(lab, (int, np.integer)) else str(lab)
            want = 1 if str(lab).lower().startswith("yawn") else 0
            img = row[img_col]
            data = img["bytes"] if isinstance(img, dict) else img
            frame = cv2.imdecode(np.frombuffer(data, np.uint8), cv2.IMREAD_COLOR)
            if frame is None:
                continue
            pts = lm.points(frame)
            mar = lm.mar(frame) if pts is not None else None
            if mar is None:
                continue
            if (want == 1 and mar < 0.5) or (want == 0 and mar > 0.3):
                continue  # label from the generation prompt, picture disagrees
            c = mouth_crop(luma565(frame), pts)
            if c is not None:
                xs.append(c.astype(np.uint8))
                ys.append(want)
        log("HF", f, "kept so far", len(xs))
    return np.array(xs), np.array(ys, np.int64)


def load_board(board_dir):
    """D-024: labelled mouth crops from this board's camera (tools/crops_from_log.py .npz files, 48x48 at
    margin 1.5 like the crops here). Y = mouth held wide open, O/C/T/S = not a yawn. Split: whole runs when
    there are 3 or more, else every 7 blocks of 15 s give 5 train, 1 val, 1 test."""
    import glob
    xs, ys, gs, rs = [], [], [], []
    for i, f in enumerate(sorted(glob.glob(os.path.join(board_dir, "*.npz")))):
        z = np.load(f)
        if len(z["mouth_x"]) == 0:
            continue
        xs.append(z["mouth_x"])
        ys.append(z["mouth_y"].astype(np.int64))
        gs.append(i * 100000 + z["mouth_t"] // 15000)
        rs.append(np.full(len(z["mouth_x"]), i))
    if not xs:
        return None
    x, y, g, r = np.concatenate(xs), np.concatenate(ys), np.concatenate(gs), np.concatenate(rs)
    ur = sorted(set(r.tolist()))
    if len(ur) >= 3:
        va, te = r == ur[-2], r == ur[-1]
    else:
        order = {b: k for k, b in enumerate(sorted(set(g.tolist())))}
        k = np.array([order[b] % 7 for b in g.tolist()])
        va, te = k == 5, k == 6
    log("board mouth crops %d (yawn %d) from %d runs; train/val/test %d/%d/%d" % (
        len(x), int(y.sum()), len(ur), int((~(va | te)).sum()), int(va.sum()), int(te.sum())))
    return x, y, ~(va | te), va, te


def save_grid(path, imgs, labels, n=64):
    import cv2
    if len(imgs) == 0:
        return
    idx = np.random.choice(len(imgs), min(n, len(imgs)), replace=False)
    tiles = []
    for i in idx:
        t = cv2.cvtColor(imgs[i], cv2.COLOR_GRAY2BGR)
        cv2.rectangle(t, (0, 0), (BASE - 1, BASE - 1), (0, 0, 255) if labels[i] else (0, 200, 0), 1)
        tiles.append(t)
    while len(tiles) % 8:
        tiles.append(np.zeros_like(tiles[0]))
    rows = [np.hstack(tiles[i:i + 8]) for i in range(0, len(tiles), 8)]
    cv2.imwrite(path, cv2.resize(np.vstack(rows), None, fx=2, fy=2, interpolation=cv2.INTER_NEAREST))


# ----------------------------------------------------------------------------- model
def build_model():
    import torch.nn as nn
    w = (16, 32, 64, 64)

    def block(i, o, pool=True):
        layers = [nn.Conv2d(i, o, 3, padding=1, bias=False), nn.BatchNorm2d(o), nn.ReLU(inplace=True)]
        if pool:
            layers.append(nn.MaxPool2d(2))
        return layers

    class MouthNet(nn.Module):
        def __init__(self):
            super().__init__()
            self.features = nn.Sequential(*block(1, w[0]), *block(w[0], w[1]), *block(w[1], w[2]),
                                          *block(w[2], w[3], pool=False))
            self.pool = nn.AdaptiveAvgPool2d(1)
            self.head = nn.Linear(w[3], 1)

        def forward(self, x):
            return self.head(self.pool(self.features(x)).flatten(1))

    return MouthNet()


def center(x):
    """B x 1 x BASE x BASE (0..1) -> B x 1 x 32 x 32: the firmware crop (no augmentation)"""
    import torch.nn.functional as F
    import torch
    B = x.shape[0]
    th = torch.zeros(B, 2, 3)
    th[:, 0, 0] = th[:, 1, 1] = 1.0 / MARGIN
    grid = F.affine_grid(th, (B, 1, NET, NET), align_corners=False)
    return F.grid_sample(x, grid, mode="bilinear", padding_mode="border", align_corners=False)


def augment(x):
    """random zoom +-12 %, shift +-10 %, roll +-8 deg, flip, gamma, contrast, noise, blur, low resolution"""
    import torch
    import torch.nn.functional as F
    B = x.shape[0]
    s = (1.0 / MARGIN) * torch.empty(B).uniform_(0.88, 1.12)
    r = torch.empty(B).uniform_(-8, 8) * math.pi / 180
    th = torch.zeros(B, 2, 3)
    th[:, 0, 0] = s * torch.cos(r)
    th[:, 0, 1] = -s * torch.sin(r)
    th[:, 1, 0] = s * torch.sin(r)
    th[:, 1, 1] = s * torch.cos(r)
    th[:, :, 2] = torch.empty(B, 2).uniform_(-0.1, 0.1) / MARGIN
    flip = torch.rand(B) < 0.5
    th[flip, 0, :] *= -1
    th[flip, 0, 2] *= -1
    grid = F.affine_grid(th, (B, 1, NET, NET), align_corners=False)
    y = F.grid_sample(x, grid, mode="bilinear", padding_mode="border", align_corners=False)
    low = torch.rand(B) < 0.4
    if low.any():
        k = random.choice([12, 16, 20, 24])
        y[low] = F.interpolate(F.interpolate(y[low], size=(k, k), mode="area"), size=(NET, NET), mode="bilinear",
                               align_corners=False)
    g = torch.empty(B, 1, 1, 1).uniform_(0.6, 1.6)
    y = y.clamp(1e-4, 1) ** g
    c = torch.empty(B, 1, 1, 1).uniform_(0.6, 1.3)
    m = y.mean(dim=(2, 3), keepdim=True)
    y = (y - m) * c + m + torch.empty(B, 1, 1, 1).uniform_(-0.15, 0.15)
    y = y + torch.randn_like(y) * torch.empty(B, 1, 1, 1).uniform_(0, 0.04)
    return y.clamp(0, 1)


def main():
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(encoding="utf-8", errors="replace")
        except Exception:
            pass
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--epochs", type=int, default=40)
    ap.add_argument("--batch", type=int, default=256)
    ap.add_argument("--every", type=int, default=3, help="use every n-th video frame")
    ap.add_argument("--per-video", type=int, default=400)
    ap.add_argument("--hf-max", type=int, default=3000)
    ap.add_argument("--firmware-models", default="")
    ap.add_argument("--data-only", action="store_true")
    ap.add_argument("--board", default="", help="D-024: folder of board crop .npz files (tools/crops_from_log.py)")
    a = ap.parse_args()
    try:
        import truststore
        truststore.inject_into_ssl()
    except Exception:
        pass
    os.makedirs(a.out, exist_ok=True)
    random.seed(0)
    np.random.seed(0)
    cache = os.path.join(a.out, "mouth_crops.npz")
    if os.path.exists(cache):
        z = np.load(cache, allow_pickle=False)
        yx, yy, ys, yk = z["yx"], z["yy"], z["ys"], z["yk"]
        hx, hy = z["hx"], z["hy"]
        log("loaded cached crops", len(yx), len(hx))
    else:
        lm = Landmarks(a.out)
        yx, yy, ys, yk = load_yawdd(a.out, lm, a.every, a.per_video)
        h = load_hf(a.out, lm, a.hf_max)
        hx, hy = (h if h is not None else (np.zeros((0, BASE, BASE), np.uint8), np.zeros(0, np.int64)))
        np.savez_compressed(cache, yx=yx, yy=yy, ys=ys, yk=yk, hx=hx, hy=hy)
    log("YawDD crops %d (yawn %d, talking %d) persons %d; HF crops %d (yawn %d)" % (
        len(yx), int(np.sum(yy)), int(np.sum(yk == "talk")), len(set(ys.tolist())), len(hx), int(np.sum(hy))))
    save_grid(os.path.join(a.out, "preview_yawdd.png"), yx, yy)
    save_grid(os.path.join(a.out, "preview_hf.png"), hx, hy)
    if len(yx) == 0:
        log("FAILED: no YawDD frames. Put the YawDD videos under", os.path.join(a.out, "yawdd"))
        sys.exit(2)
    if a.data_only:
        return

    import torch
    torch.manual_seed(0)
    persons = sorted(set(ys.tolist()))
    random.shuffle(persons)
    n = len(persons)
    test_p, val_p = set(persons[: max(1, n // 7)]), set(persons[max(1, n // 7): max(2, 2 * n // 7)])
    te = np.array([s in test_p for s in ys])
    va = np.array([s in val_p for s in ys])
    tr = ~(te | va)
    log("persons train/val/test: %d/%d/%d" % (n - len(test_p) - len(val_p), len(val_p), len(test_p)))
    X = torch.from_numpy(yx.astype(np.float32) / 255.0).unsqueeze(1)
    Y = torch.from_numpy(yy.astype(np.float32))
    Xh = torch.from_numpy(hx.astype(np.float32) / 255.0).unsqueeze(1) if len(hx) else None
    Yh = torch.from_numpy(hy.astype(np.float32)) if len(hx) else None
    board = load_board(a.board) if a.board else None
    if board:
        bx, by, b_tr, b_va, b_te = board
        Xb = torch.from_numpy(bx.astype(np.float32) / 255.0).unsqueeze(1)
        Yb = torch.from_numpy(by.astype(np.float32))
        btri = np.where(b_tr)[0]
        bpos = max(1, int(np.sum(by[btri] == 1)))
        bneg = max(1, int(np.sum(by[btri] == 0)))
        bwts = torch.tensor([1.0 / bpos if by[i] == 1 else 1.0 / bneg for i in btri], dtype=torch.float64)
    tri = np.where(tr)[0]
    w_pos = 1.0 / max(1, int(np.sum(yy[tri] == 1)))
    w_neg = 1.0 / max(1, int(np.sum(yy[tri] == 0)))
    wts = torch.tensor([w_pos if yy[i] == 1 else w_neg for i in tri], dtype=torch.float64)
    model = build_model()
    nparams = sum(p.numel() for p in model.parameters())
    opt = torch.optim.AdamW(model.parameters(), lr=2e-3, weight_decay=1e-4)
    steps = max(20, len(tri) // a.batch)
    sched = torch.optim.lr_scheduler.OneCycleLR(opt, max_lr=3e-3, total_steps=a.epochs * steps)
    lossf = torch.nn.BCEWithLogitsLoss()

    def predict(x):
        model.eval()
        out = []
        with torch.no_grad():
            for i in range(0, len(x), 512):
                out.append(model(center(x[i:i + 512])).squeeze(1))
        model.train()
        return torch.cat(out).numpy() if out else np.zeros(0)

    def rates(logits, y, thr=0.5):
        p = 1 / (1 + np.exp(-logits))
        pos, neg = y == 1, y == 0
        tpr = float(np.mean(p[pos] >= thr)) if pos.any() else None
        tnr = float(np.mean(p[neg] < thr)) if neg.any() else None
        bal = (tpr + tnr) / 2 if tpr is not None and tnr is not None else None
        return {"yawn_recall": tpr, "no_yawn_ok": tnr, "balanced": bal}

    best, best_state = -1, None
    t0 = time.time()
    for ep in range(a.epochs):
        tot = 0.0
        for _ in range(steps):
            share = a.batch // 2 if board and len(btri) else a.batch * 3 // 4  # board crops: a quarter of each batch
            idx = tri[torch.multinomial(wts, share, replacement=True).numpy()]
            xb, yb = X[idx], Y[idx]
            if board and len(btri):
                j = btri[torch.multinomial(bwts, a.batch // 4, replacement=True).numpy()]
                xb, yb = torch.cat([xb, Xb[j]]), torch.cat([yb, Yb[j]])
            if Xh is not None:
                j = torch.randint(0, len(Xh), (a.batch // 4,))
                xb, yb = torch.cat([xb, Xh[j]]), torch.cat([yb, Yh[j]])
            loss = lossf(model(augment(xb)).squeeze(1), yb * 0.95 + 0.025)
            opt.zero_grad()
            loss.backward()
            opt.step()
            sched.step()
            tot += loss.item()
        r = rates(predict(X[va]), yy[va])
        score = r["balanced"]
        if board and b_va.any():
            rb = rates(predict(Xb[b_va]), by[b_va])
            r["board"] = rb
            if score is not None and rb["balanced"] is not None:
                score = (score + rb["balanced"]) / 2  # model chosen on both the public and this camera's crops
        log("epoch %d/%d loss %.4f val %s %.0fs" % (ep + 1, a.epochs, tot / steps, r, time.time() - t0))
        if score is not None and score > best:
            best = score
            best_state = {k: v.clone() for k, v in model.state_dict().items()}
    if best_state:
        model.load_state_dict(best_state)
    talk = te & (yk == "talk")
    report = {"params": nparams, "best_val": best, "test": rates(predict(X[te]), yy[te]),
              "test_talking_frames_ok": rates(predict(X[talk]), yy[talk])["no_yawn_ok"] if talk.any() else None,
              "crop": {"down": MOUTH_DOWN, "side": MOUTH_SIDE, "net": NET}}
    if board and b_te.any():
        report["test_board"] = rates(predict(Xb[b_te]), by[b_te])
    log("float test:", json.dumps(report))

    # ---------------- ONNX and int8 .espdl
    onnx_path = os.path.join(a.out, "mouth_yawn.onnx")
    model.eval()
    try:
        torch.onnx.export(model, torch.zeros(1, 1, NET, NET), onnx_path, opset_version=13, input_names=["input"],
                          output_names=["logit"], do_constant_folding=True, dynamo=False)
    except TypeError:
        torch.onnx.export(model, torch.zeros(1, 1, NET, NET), onnx_path, opset_version=13, input_names=["input"],
                          output_names=["logit"], do_constant_folding=True)
    try:
        import onnx
        from onnxsim import simplify
        m, ok = simplify(onnx.load(onnx_path))
        if ok:
            onnx.save(onnx.shape_inference.infer_shapes(m), onnx_path)
    except Exception as e:
        log("onnxsim skipped:", e)
    from esp_ppq import QuantizationSettingFactory
    from esp_ppq.api import espdl_quantize_onnx
    from esp_ppq.executor import TorchExecutor
    ci = np.random.permutation(tri)[:1024]
    calib = center(X[ci])
    loader = torch.utils.data.DataLoader(calib, batch_size=32, shuffle=True)
    espdl_path = os.path.join(a.out, "mouth_yawn.espdl")
    graph = espdl_quantize_onnx(
        onnx_import_file=onnx_path, espdl_export_file=espdl_path, calib_dataloader=loader, calib_steps=32,
        input_shape=[1, 1, NET, NET], target="esp32s3", num_of_bits=8, collate_fn=lambda b: b.to("cpu"),
        setting=QuantizationSettingFactory.espdl_setting(), device="cpu", error_report=True, skip_export=False,
        export_test_values=False, verbose=0)
    ex = TorchExecutor(graph=graph, device="cpu")

    def q_predict(x):
        out = []
        with torch.no_grad():
            for i in range(0, len(x), 64):
                out.append(ex(x[i:i + 64])[0].reshape(-1).cpu().numpy())
        return np.concatenate(out) if out else np.zeros(0)

    report["quantized_test"] = rates(q_predict(center(X[te])), yy[te])
    log("int8 test:", json.dumps(report["quantized_test"]))
    # ---------------- test vectors for the board self-test (2 no-yawn, 2 yawn from the test persons)
    tei = np.where(te)[0]
    pick = [i for i in tei if yy[i] == 0][:2] + [i for i in tei if yy[i] == 1][:2]
    tv = center(X[pick])
    tq = q_predict(tv)
    hdr = os.path.join(a.out, "mouth_yawn_testvec.h")
    with open(hdr, "w") as f:
        f.write("// Generated by train_yawn.py: 4 test crops (2 no yawn, 2 yawn) and the int8 model logit.\n")
        f.write("#pragma once\n#include <stdint.h>\n#define YAWN_TV_N 4\n#define YAWN_TV_SIZE %d\n" % NET)
        f.write("static const int8_t YAWN_TV_LABEL[YAWN_TV_N] = {%s};\n" % ",".join(str(int(yy[i])) for i in pick))
        f.write("static const float YAWN_TV_LOGIT[YAWN_TV_N] = {%s};\n" % ",".join("%.4ff" % v for v in tq))
        f.write("static const uint8_t YAWN_TV_PIX[YAWN_TV_N][YAWN_TV_SIZE * YAWN_TV_SIZE] = {\n")
        for t in tv.numpy():
            f.write("  {" + ",".join(str(int(round(v * 255))) for v in t.ravel()) + "},\n")
        f.write("};\n")
    report["espdl_bytes"] = os.path.getsize(espdl_path)
    with open(os.path.join(a.out, "report.json"), "w") as f:
        json.dump(report, f, indent=2)
    if a.firmware_models:
        import shutil
        os.makedirs(a.firmware_models, exist_ok=True)
        shutil.copy(espdl_path, os.path.join(a.firmware_models, "mouth_yawn.espdl"))
        shutil.copy(hdr, os.path.join(a.firmware_models, "mouth_yawn_testvec.h"))
        log("copied model to", a.firmware_models)
    log("TRAIN_DONE", json.dumps(report))


if __name__ == "__main__":
    main()
