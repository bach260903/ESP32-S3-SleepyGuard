"""Train a small eye open/closed CNN for ESP32-S3 and export it as .espdl (esp-ppq, int8).

Input : 1 x 1 x 32 x 32 grey, values 0..1, a square crop centred on the eye keypoint
        (firmware: side = SPIKE_EYE_CROP_K x distance between the eyes).
Output: 1 logit, sigmoid(logit) = probability that the eye is CLOSED.

Data (public, downloaded by this script):
  * MRL Eye Dataset (near-infrared eye crops, labels: eye state, glasses, reflections)
    http://mrl.cs.vsb.cz/data/eyedataset/mrlEyes_2018_01.zip
  * Hugging Face MichalMlodawski/closed-open-eyes (synthetic visible-light faces with eye
    boxes and an open/closed label, licence odc-by); only the first parquet files are used.

The training images are public data. Nothing from the board camera is stored (D-009).
ASCII only. Run with the venv made by train_eye.ps1:  python train_eye.py --out <dir>
"""
import argparse
import io
import json
import math
import os
import random
import sys
import time
import urllib.request
import zipfile

import numpy as np
import cv2

BASE = 48      # stored crop size; the nominal eye crop is the central 32/48 of it
NET = 32       # network input size
MARGIN = BASE / NET  # 1.5: stored crop covers 1.5 x the nominal crop
MRL_URL = "http://mrl.cs.vsb.cz/data/eyedataset/mrlEyes_2018_01.zip"
HF_REPO = "MichalMlodawski/closed-open-eyes"
HF_EYE_K = 1.65  # nominal crop side = 1.65 x eye box width (firmware: 0.80 x eye distance, VGA frame)
MRL_ZOOM = 1.22  # MRL images are tighter eye crops: widen them to the same framing (border replicated)


def log(*a):
    print(time.strftime("%H:%M:%S"), *a, flush=True)


# ----------------------------------------------------------------------------- data
MRL_URLS = [MRL_URL, MRL_URL.replace("http://", "https://")]


def download(urls, path):
    """Download with Python first (OS trust store via truststore), then with PowerShell, which
    uses the Windows certificate store (works behind antivirus HTTPS scanning)."""
    if os.path.exists(path) and os.path.getsize(path) > 0:
        log("have", path)
        return
    tmp = path + ".part"
    errors = []
    for url in urls:
        try:
            log("downloading", url)
            with urllib.request.urlopen(url, timeout=60) as r, open(tmp, "wb") as f:
                total = int(r.headers.get("Content-Length", 0))
                done, last = 0, 0
                while True:
                    blk = r.read(1 << 20)
                    if not blk:
                        break
                    f.write(blk)
                    done += len(blk)
                    if total and done - last > 25 * (1 << 20):
                        last = done
                        log("  %.0f / %.0f MB" % (done / 2**20, total / 2**20))
            os.replace(tmp, path)
            return
        except Exception as e:
            errors.append("%s: %s" % (url, e))
            log("python download failed:", e)
    if os.name == "nt":
        import subprocess
        for url in urls:
            log("trying PowerShell download", url)
            cmd = ("$ProgressPreference='SilentlyContinue'; "
                   "Invoke-WebRequest -UseBasicParsing -Uri '%s' -OutFile '%s'" % (url, tmp))
            r = subprocess.run(["powershell", "-NoProfile", "-Command", cmd])
            if r.returncode == 0 and os.path.exists(tmp) and os.path.getsize(tmp) > 1 << 20:
                os.replace(tmp, path)
                log("downloaded with PowerShell:", os.path.getsize(path) // 2**20, "MB")
                return
            errors.append("%s: PowerShell exit %d" % (url, r.returncode))
    raise RuntimeError("download failed: " + " | ".join(errors))


def pad_square_center(img, cx, cy, side):
    """Square crop of `side` px centred at (cx, cy), border replicated, resized to BASE x BASE."""
    side_i = max(2, int(round(side)))
    x0 = int(round(cx - side / 2.0))
    y0 = int(round(cy - side / 2.0))
    pad = side_i
    p = cv2.copyMakeBorder(img, pad, pad, pad, pad, cv2.BORDER_REPLICATE)
    crop = p[y0 + pad:y0 + pad + side_i, x0 + pad:x0 + pad + side_i]
    interp = cv2.INTER_AREA if side_i > BASE else cv2.INTER_LINEAR
    return cv2.resize(crop, (BASE, BASE), interpolation=interp)


def load_mrl(data_dir, max_per_subject):
    zpath = os.path.join(data_dir, "mrlEyes_2018_01.zip")
    download(MRL_URLS, zpath)
    if not zipfile.is_zipfile(zpath):
        os.replace(zpath, zpath + ".bad")
        raise RuntimeError("MRL download is not a zip file (saved as .bad)")
    xs, ys, subj, glasses, refl = [], [], [], [], []
    per = {}
    with zipfile.ZipFile(zpath) as z:
        names = [n for n in z.namelist() if n.lower().endswith(".png")]
        random.Random(0).shuffle(names)
        log("MRL images in zip:", len(names))
        for n in names:
            parts = os.path.basename(n)[:-4].split("_")
            if len(parts) < 8:
                continue
            sid = parts[0]
            if per.get(sid, 0) >= max_per_subject:
                continue
            img = cv2.imdecode(np.frombuffer(z.read(n), np.uint8), cv2.IMREAD_GRAYSCALE)
            if img is None or min(img.shape) < 8:
                continue
            h, w = img.shape
            side = max(h, w) * MRL_ZOOM * MARGIN  # whole image is a little tighter than the nominal crop
            xs.append(pad_square_center(img, w / 2.0, h / 2.0, side))
            ys.append(0 if parts[4] == "1" else 1)  # eye state 1 = open -> label 0
            subj.append(int(sid[1:]))
            glasses.append(int(parts[3]))
            refl.append(int(parts[5]))
            per[sid] = per.get(sid, 0) + 1
    log("MRL used:", len(xs), "closed:", int(np.sum(ys)))
    return (np.stack(xs), np.array(ys, np.int64), np.array(subj), np.array(glasses), np.array(refl))


def box_format(rows, sizes):
    """Decide whether eye boxes are x1,y1,x2,y2 or x,y,w,h, and whether normalised."""
    norm = all(max(abs(v) for v in b) <= 1.5 for b in rows if len(b) == 4)
    xyxy = 0
    for b, (w, h) in zip(rows, sizes):
        if len(b) != 4:
            continue
        a, c = (b[0], b[2])
        xyxy += c > a
    fmt = "xyxy" if xyxy > 0.8 * len(rows) else "xywh"
    return fmt, norm


def to_xyxy(b, fmt, norm, w, h):
    b = [float(v) for v in b]
    if norm:
        b = [b[0] * w, b[1] * h, b[2] * w, b[3] * h]
    if fmt == "xywh":
        b = [b[0], b[1], b[0] + b[2], b[1] + b[3]]
    return b


def load_hf(data_dir, n_files, max_images):
    try:
        from huggingface_hub import HfApi, hf_hub_download
        import pyarrow.parquet as pq
    except Exception as e:  # pragma: no cover
        log("HF skipped:", e)
        return None
    try:
        files = sorted(f for f in HfApi().list_repo_files(HF_REPO, repo_type="dataset") if f.endswith(".parquet"))
    except Exception as e:
        log("HF listing failed, skipped:", e)
        return None
    # files are small (about 100 rows) and grouped by label: take them evenly across the list
    if len(files) > n_files:
        step = len(files) / float(n_files)
        files = [files[int(i * step)] for i in range(n_files)]
    log("HF parquet files used:", len(files))
    xs, ys, ids = [], [], []
    fmt = norm = None
    for f in files:
        try:
            p = hf_hub_download(HF_REPO, f, repo_type="dataset", cache_dir=os.path.join(data_dir, "hf"))
        except Exception as e:
            log("HF download failed, skipped:", f, e)
            continue
        pf = pq.ParquetFile(p)
        names = pf.schema_arrow.names
        cols = {c.lower(): c for c in names}
        if not xs:
            log("HF", f, "rows", pf.metadata.num_rows, "columns", names)
        lab_c, l_c, r_c, im_c = cols.get("label"), cols.get("left_eye_react"), cols.get("right_eye_react"), cols.get("image_data")
        id_c = cols.get("image_id")
        if None in (lab_c, l_c, r_c, im_c):
            log("HF unexpected columns, skipped")
            return None
        use = [c for c in (id_c, lab_c, l_c, r_c, im_c) if c]
        for batch in pf.iter_batches(batch_size=256, columns=use):
            d = batch.to_pydict()
            n = batch.num_rows
            if fmt is None:
                probe = [b for b in d[l_c] if b]
                fmt, norm = box_format(probe, [(0, 0)] * len(probe))
            for i in range(n):
                if len(xs) >= max_images:
                    break
                im = d[im_c][i]
                raw = (im.get("file") or im.get("bytes")) if isinstance(im, dict) else im
                if raw is None:
                    continue
                img = cv2.imdecode(np.frombuffer(raw, np.uint8), cv2.IMREAD_GRAYSCALE)
                if img is None:
                    continue
                h, w = img.shape
                if not ids:
                    log("HF eye box format:", fmt, "normalised:", norm, "first image size:", w, h,
                        "first boxes:", d[l_c][i], d[r_c][i], "label:", d[lab_c][i])
                closed = 1 if str(d[lab_c][i]).lower().startswith("closed") else 0
                for bx in (d[l_c][i], d[r_c][i]):
                    if not bx or len(bx) != 4:
                        continue
                    x1, y1, x2, y2 = to_xyxy(bx, fmt, norm, w, h)
                    bw = x2 - x1
                    if bw < 6 or x1 < 0 or y1 < 0 or x2 > w or y2 > h:
                        continue
                    xs.append(pad_square_center(img, (x1 + x2) / 2.0, (y1 + y2) / 2.0, HF_EYE_K * bw * MARGIN))
                    ys.append(closed)
                    ids.append(int(d[id_c][i]) if id_c else len(ids))
            if len(xs) >= max_images:
                break
        nfile = files.index(f) + 1
        if nfile % 10 == 0:
            log("HF files %d/%d crops %d closed %d" % (nfile, len(files), len(xs), int(np.sum(ys))))
        if len(xs) >= max_images:
            break
    if not xs:
        return None
    log("HF eye crops:", len(xs), "closed:", int(np.sum(ys)))
    if np.sum(ys) < 0.2 * len(ys) or np.sum(ys) > 0.8 * len(ys):
        log("HF labels too one-sided, HF data not used")
        return None
    return np.stack(xs), np.array(ys, np.int64), np.array(ids)


def load_board(board_dir, kind):
    """D-024: labelled crops from this board's camera (tools/crops_from_log.py .npz files): 48x48 at margin
    1.5 like the stored crops here. Returns (x, y, group): group splits val/test by run, or by 15 s blocks
    of a run when there are fewer than 3 runs (frames close in time look alike)."""
    import glob
    xs, ys, groups, runs = [], [], [], []
    for i, f in enumerate(sorted(glob.glob(os.path.join(board_dir, "*.npz")))):
        z = np.load(f)
        x = z[kind + "_x"]
        if len(x) == 0:
            continue
        xs.append(x)
        ys.append(z[kind + "_y"].astype(np.float32))
        groups.append(i * 100000 + z[kind + "_t"] // 15000)
        runs.append(np.full(len(x), i))
    if not xs:
        return None
    x, y, g, r = np.concatenate(xs), np.concatenate(ys), np.concatenate(groups), np.concatenate(runs)
    log("board crops (%s): %d from %d runs, positive %d" % (kind, len(x), len(set(r.tolist())), int(y.sum())))
    return x, y, g, r


def board_split(groups, runs):
    """train / val / test masks for board crops: whole runs when there are 3 or more, else 15 s blocks."""
    ur = sorted(set(runs.tolist()))
    if len(ur) >= 3:
        va, te = runs == ur[-2], runs == ur[-1]
    else:
        order = {g: k for k, g in enumerate(sorted(set(groups.tolist())))}
        k = np.array([order[g] % 7 for g in groups.tolist()])  # every 7 blocks: 5 train, 1 val, 1 test
        va, te = k == 5, k == 6
    return ~(va | te), va, te


def save_grid(path, imgs, labels, n=64):
    n = min(n, len(imgs))
    idx = np.linspace(0, len(imgs) - 1, n).astype(int)
    cols = 8
    rows = int(math.ceil(n / cols))
    grid = np.full((rows * (NET + 12), cols * (NET + 4)), 255, np.uint8)
    for k, i in enumerate(idx):
        r, c = divmod(k, cols)
        crop = center_crop(imgs[i])
        y0, x0 = r * (NET + 12), c * (NET + 4)
        grid[y0:y0 + NET, x0:x0 + NET] = crop
        cv2.putText(grid, "C" if labels[i] else "O", (x0 + 12, y0 + NET + 10), cv2.FONT_HERSHEY_PLAIN, 0.8, 0, 1)
    cv2.imwrite(path, cv2.resize(grid, None, fx=3, fy=3, interpolation=cv2.INTER_NEAREST))


def center_crop(base_img):
    """Nominal crop (central 32 of 48): what the firmware feeds the model."""
    o = (BASE - NET) // 2
    return base_img[o:o + NET, o:o + NET]


def lowres(img32, size):
    return cv2.resize(cv2.resize(img32, (size, size), interpolation=cv2.INTER_AREA), (NET, NET),
                      interpolation=cv2.INTER_LINEAR)


# ----------------------------------------------------------------------------- model
def build_model(arch="v3"):
    import torch.nn as nn
    widths = (16, 32, 64, 64) if arch == "v2" else (24, 48, 96, 96)

    def block(i, o, pool=True):
        layers = [nn.Conv2d(i, o, 3, padding=1, bias=False), nn.BatchNorm2d(o), nn.ReLU(inplace=True)]
        if pool:
            layers.append(nn.MaxPool2d(2))
        return layers

    class EyeNet(nn.Module):
        def __init__(self):
            super().__init__()
            w = widths
            self.features = nn.Sequential(*block(1, w[0]), *block(w[0], w[1]), *block(w[1], w[2]),
                                          *block(w[2], w[3], pool=False))
            self.pool = nn.AdaptiveAvgPool2d(1)
            self.head = nn.Linear(w[3], 1)

        def forward(self, x):
            x = self.pool(self.features(x))
            return self.head(x.flatten(1))

    return EyeNet()


def augment(x):
    """x: B x 1 x 48 x 48 in 0..1 -> B x 1 x 32 x 32, mimicking the board camera."""
    import torch
    import torch.nn.functional as F
    B = x.shape[0]
    dev = x.device
    k = 1.0 / MARGIN  # nominal crop half size in normalised base coords
    s = torch.empty(B, device=dev).uniform_(0.8, 1.25) * k
    rot = torch.empty(B, device=dev).uniform_(-12, 12) * math.pi / 180
    tx = torch.empty(B, device=dev).uniform_(-0.20, 0.20) * 2 * k
    ty = torch.empty(B, device=dev).uniform_(-0.20, 0.20) * 2 * k
    flip = torch.where(torch.rand(B, device=dev) < 0.5, -1.0, 1.0)
    cos, sin = torch.cos(rot) * s, torch.sin(rot) * s
    theta = torch.stack([torch.stack([cos * flip, -sin, tx], 1), torch.stack([sin * flip, cos, ty], 1)], 1)
    grid = F.affine_grid(theta, (B, 1, NET, NET), align_corners=False)
    y = F.grid_sample(x, grid, mode="bilinear", padding_mode="border", align_corners=False)
    # lower resolution: on the VGA frame the eye crop is about 25-45 px, sometimes less
    if random.random() < 0.6:
        r = random.randint(12, 30)
        y = F.interpolate(F.interpolate(y, size=(r, r), mode="area"), size=(NET, NET), mode="bilinear",
                          align_corners=False)
    # blur
    if random.random() < 0.3:
        y = F.avg_pool2d(F.pad(y, (1, 1, 1, 1), mode="replicate"), 3, stride=1)
    # photometric
    c = torch.empty(B, 1, 1, 1, device=dev).uniform_(0.6, 1.4)
    b = torch.empty(B, 1, 1, 1, device=dev).uniform_(-0.2, 0.2)
    g = torch.empty(B, 1, 1, 1, device=dev).uniform_(0.7, 1.5)
    y = ((y - 0.5) * c + 0.5 + b).clamp(0, 1) ** g
    # glare spot on a lens
    m = (torch.rand(B, 1, 1, 1, device=dev) < 0.25).float()
    yy, xx = torch.meshgrid(torch.arange(NET, device=dev), torch.arange(NET, device=dev), indexing="ij")
    cx = torch.empty(B, 1, 1, 1, device=dev).uniform_(4, NET - 4)
    cy = torch.empty(B, 1, 1, 1, device=dev).uniform_(4, NET - 4)
    sg = torch.empty(B, 1, 1, 1, device=dev).uniform_(1.5, 4.0)
    amp = torch.empty(B, 1, 1, 1, device=dev).uniform_(0.4, 1.0)
    spot = torch.exp(-((xx - cx) ** 2 + (yy - cy) ** 2) / (2 * sg ** 2))
    y = (y + m * amp * spot).clamp(0, 1)
    # spectacle frame rim: dark horizontal band near the top or bottom
    for i in range(B):
        if random.random() < 0.2:
            t = random.randint(1, 3)
            r0 = random.choice([random.randint(0, 8), random.randint(NET - 10, NET - t)])
            y[i, :, r0:r0 + t, :] *= random.uniform(0.15, 0.5)
    # sensor noise
    y = (y + torch.randn_like(y) * random.uniform(0.0, 0.05)).clamp(0, 1)
    return y


def eval_tensor(x48, low=None):
    """Deterministic firmware-like preprocessing: nominal crop, optional low resolution."""
    out = []
    for im in x48:
        c = center_crop(im).copy()
        if low:
            c = lowres(c, low)
        out.append(c)
    return np.stack(out)[:, None].astype(np.float32) / 255.0


def rates_at(logits, y, thr=0.8):
    """Firmware view at the fixed threshold: share of open eyes read closed, closed eyes read open."""
    p = 1 / (1 + np.exp(-logits))
    fo = float(np.mean(p[y == 0] >= thr)) if np.any(y == 0) else float("nan")
    fc = float(np.mean(p[y == 1] < thr)) if np.any(y == 1) else float("nan")
    return {"open_read_closed": round(fo, 4), "closed_read_open": round(fc, 4)}


def accuracy(logits, y):
    p = 1 / (1 + np.exp(-logits))
    pred = (p > 0.5).astype(int)
    acc = float(np.mean(pred == y)) if len(y) else float("nan")
    accs = [float(np.mean(pred[y == k] == k)) for k in (0, 1) if np.any(y == k)]
    return acc, float(np.mean(accs)) if accs else float("nan")


# ----------------------------------------------------------------------------- main
def main():
    for stream in (sys.stdout, sys.stderr):  # esp-ppq prints non-ASCII tables; Windows console is cp1252
        try:
            stream.reconfigure(encoding="utf-8", errors="replace")
        except Exception:
            pass
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", required=True)
    ap.add_argument("--epochs", type=int, default=60)
    ap.add_argument("--arch", default="v3", choices=["v2", "v3"])
    ap.add_argument("--smooth", type=float, default=0.05, help="label smoothing")
    ap.add_argument("--glasses-weight", type=float, default=4.0)
    ap.add_argument("--batch", type=int, default=256)
    ap.add_argument("--mrl-per-subject", type=int, default=2500)
    ap.add_argument("--hf-files", type=int, default=120)
    ap.add_argument("--hf-max", type=int, default=24000)
    ap.add_argument("--firmware-models", default="")
    ap.add_argument("--data-only", action="store_true")
    ap.add_argument("--data-dir", default="", help="cached public crops (default <out>/data)")
    ap.add_argument("--board", default="", help="D-024: folder of board crop .npz files (tools/crops_from_log.py)")
    a = ap.parse_args()
    try:
        import truststore  # use the Windows certificate store for HTTPS (antivirus scanning, proxies)
        truststore.inject_into_ssl()
        log("truststore: using the OS certificate store")
    except Exception as e:
        log("truststore not used:", e)
    os.makedirs(a.out, exist_ok=True)
    data_dir = a.data_dir or os.path.join(a.out, "data")
    os.makedirs(data_dir, exist_ok=True)
    random.seed(0)
    np.random.seed(0)

    cache = os.path.join(data_dir, "crops_v3_vga.npz")
    if os.path.exists(cache):
        z = np.load(cache)
        mrl = (z["mx"], z["my"], z["ms"], z["mg"], z["mr"])
        hf = (z["hx"], z["hy"], z["hi"]) if "hx" in z and len(z["hx"]) else None
        log("loaded cached crops", len(mrl[0]), 0 if hf is None else len(hf[0]))
    else:
        mrl = load_mrl(data_dir, a.mrl_per_subject)
        hf = load_hf(data_dir, a.hf_files, a.hf_max)
        np.savez_compressed(cache, mx=mrl[0], my=mrl[1], ms=mrl[2], mg=mrl[3], mr=mrl[4],
                            **({"hx": hf[0], "hy": hf[1], "hi": hf[2]} if hf else {}))
    save_grid(os.path.join(a.out, "preview_mrl.png"), mrl[0], mrl[1])
    if hf:
        save_grid(os.path.join(a.out, "preview_hf.png"), hf[0], hf[1])
    log("previews written")
    if a.data_only:
        return

    import torch
    import torch.nn as nn
    torch.manual_seed(0)
    torch.set_num_threads(max(1, os.cpu_count() or 1))

    # subject-disjoint split for MRL, id-based split for HF
    subjects = sorted(set(mrl[2].tolist()))
    rs = random.Random(1)
    rs.shuffle(subjects)
    val_s, test_s = set(subjects[:4]), set(subjects[4:8])
    m_tr = np.array([s not in val_s and s not in test_s for s in mrl[2]])
    m_va = np.array([s in val_s for s in mrl[2]])
    m_te = np.array([s in test_s for s in mrl[2]])
    parts = {"mrl": (mrl[0], mrl[1], m_tr, m_va, m_te)}
    if hf:
        h = hf[2] % 10
        parts["hf"] = (hf[0], hf[1], h >= 2, h == 0, h == 1)
    board = load_board(a.board, "eye") if a.board else None
    if board:
        b_tr, b_va, b_te = board_split(board[2], board[3])
        parts["board"] = (board[0], board[1], b_tr, b_va, b_te)
    log("split:", {k: (int(v[2].sum()), int(v[3].sum()), int(v[4].sum())) for k, v in parts.items()})

    train_sets = {k: (torch.from_numpy(v[0][v[2]]).float().div_(255).unsqueeze(1), torch.from_numpy(v[1][v[2]]).float())
                  for k, v in parts.items()}
    # sampling weights: eyes behind glasses (MRL glasses=1) drawn 3x as often
    weights = {k: torch.ones(len(v[1])) for k, v in train_sets.items()}
    # MRL reflections (0 none, 1 small, 2 big) drawn more often too: glare on lenses is the hard case
    wg = np.where(mrl[3][m_tr] == 1, a.glasses_weight, 1.0) * np.where(mrl[4][m_tr] >= 1, 1.5, 1.0)
    weights["mrl"] = torch.from_numpy(wg).float()
    model = build_model(a.arch)
    log("arch:", a.arch, "epochs:", a.epochs, "label smoothing:", a.smooth, "glasses weight:", a.glasses_weight)
    nparams = sum(p.numel() for p in model.parameters())
    log("model params:", nparams)
    opt = torch.optim.AdamW(model.parameters(), lr=3e-3, weight_decay=1e-4)
    steps_per_epoch = min(800, sum(len(v[1]) for v in train_sets.values()) // a.batch)
    sched = torch.optim.lr_scheduler.OneCycleLR(opt, max_lr=3e-3, total_steps=a.epochs * steps_per_epoch)
    lossf = nn.BCEWithLogitsLoss()

    def predict(x):
        model.eval()
        outs = []
        with torch.no_grad():
            for i in range(0, len(x), 1024):
                outs.append(model(torch.from_numpy(x[i:i + 1024])).squeeze(1).numpy())
        return np.concatenate(outs) if outs else np.zeros(0)

    def evaluate(split_idx, low):
        res = {}
        for k, v in parts.items():
            sel = v[split_idx]
            if sel.sum() == 0:
                continue
            res[k] = accuracy(predict(eval_tensor(v[0][sel], low)), v[1][sel])[1]
        return res

    best, best_state = -1.0, None
    names = list(train_sets)
    for ep in range(a.epochs):
        model.train()
        t0 = time.time()
        tot = 0.0
        for st in range(steps_per_epoch):
            xb, yb = [], []
            for k in names:  # equal share of every source in each batch
                X, Y = train_sets[k]
                idx = torch.multinomial(weights[k], a.batch // len(names), replacement=True)
                xb.append(X[idx])
                yb.append(Y[idx])
            xb = augment(torch.cat(xb))
            yb = torch.cat(yb)
            yb = yb * (1 - a.smooth) + 0.5 * a.smooth
            loss = lossf(model(xb).squeeze(1), yb)
            opt.zero_grad()
            loss.backward()
            opt.step()
            sched.step()
            tot += loss.item()
        va = evaluate(3, 24)
        score = float(np.mean(list(va.values())))
        log("epoch %d/%d loss %.4f val balanced acc (24px) %s mean %.4f  %.0fs" % (
            ep + 1, a.epochs, tot / steps_per_epoch, {k: round(v, 4) for k, v in va.items()}, score, time.time() - t0))
        if score > best:
            best = score
            best_state = {k: v.clone() for k, v in model.state_dict().items()}
    model.load_state_dict(best_state)

    # ---------------- float test report
    report = {"arch": a.arch, "params": nparams, "best_val": best, "test": {}}
    for low in (None, 24, 16):
        report["test"]["full" if low is None else "low%d" % low] = evaluate(4, low)
    sel = parts["mrl"][4]
    xt, yt, gt = eval_tensor(mrl[0][sel], 24), mrl[1][sel], mrl[3][sel]
    lg = predict(xt)
    report["test"]["mrl_glasses_24"] = accuracy(lg[gt == 1], yt[gt == 1])[1] if np.any(gt == 1) else None
    report["test"]["mrl_no_glasses_24"] = accuracy(lg[gt == 0], yt[gt == 0])[1] if np.any(gt == 0) else None
    report["test"]["mrl_rates_24_thr0.8"] = rates_at(lg, yt)
    report["test"]["mrl_glasses_rates_24_thr0.8"] = rates_at(lg[gt == 1], yt[gt == 1]) if np.any(gt == 1) else None
    if "hf" in parts:
        hsel = parts["hf"][4]
        report["test"]["hf_rates_24_thr0.8"] = rates_at(predict(eval_tensor(hf[0][hsel], 24)), hf[1][hsel])
    if "board" in parts and parts["board"][4].any():
        bsel = parts["board"][4]
        report["test"]["board_rates_thr0.8"] = rates_at(predict(eval_tensor(board[0][bsel], None)), board[1][bsel])
    log("float test:", json.dumps(report["test"]))

    # ---------------- ONNX
    onnx_path = os.path.join(a.out, "eye_state.onnx")
    model.eval()
    try:
        torch.onnx.export(model, torch.zeros(1, 1, NET, NET), onnx_path, opset_version=13,
                          input_names=["input"], output_names=["logit"], do_constant_folding=True, dynamo=False)
    except TypeError:  # torch < 2.5 has no `dynamo` argument
        torch.onnx.export(model, torch.zeros(1, 1, NET, NET), onnx_path, opset_version=13,
                          input_names=["input"], output_names=["logit"], do_constant_folding=True)
    try:
        import onnx
        from onnxsim import simplify
        m, ok = simplify(onnx.load(onnx_path))
        if ok:
            onnx.save(onnx.shape_inference.infer_shapes(m), onnx_path)
    except Exception as e:
        log("onnxsim skipped:", e)
    import onnxruntime as ort
    sess = ort.InferenceSession(onnx_path)
    o = sess.run(None, {"input": xt[:1]})[0].ravel()[0]
    log("onnx check: torch %.5f onnx %.5f" % (lg[0], o))

    # ---------------- quantise for ESP32-S3
    from esp_ppq import QuantizationSettingFactory
    from esp_ppq.api import espdl_quantize_onnx
    from esp_ppq.executor import TorchExecutor
    calib = []
    for k, v in parts.items():
        idx = np.where(v[2])[0]
        np.random.shuffle(idx)
        for low in (None, 24):
            calib.append(eval_tensor(v[0][idx[:256]], low))
    calib = torch.from_numpy(np.concatenate(calib))
    loader = torch.utils.data.DataLoader(calib, batch_size=32, shuffle=True)
    espdl_path = os.path.join(a.out, "eye_state.espdl")
    setting = QuantizationSettingFactory.espdl_setting()
    graph = espdl_quantize_onnx(
        onnx_import_file=onnx_path, espdl_export_file=espdl_path, calib_dataloader=loader, calib_steps=32,
        input_shape=[1, 1, NET, NET], target="esp32s3", num_of_bits=8, collate_fn=lambda b: b.to("cpu"),
        setting=setting, device="cpu", error_report=True, skip_export=False, export_test_values=False, verbose=0)
    ex = TorchExecutor(graph=graph, device="cpu")

    def q_predict(x):
        out = []
        with torch.no_grad():
            for i in range(0, len(x), 64):
                out.append(ex(torch.from_numpy(x[i:i + 64]))[0].reshape(-1).cpu().numpy())
        return np.concatenate(out) if out else np.zeros(0)

    qrep = {}
    for k, v in parts.items():
        sel = np.where(v[4])[0][:1500]
        xq = eval_tensor(v[0][sel], 24)
        ql = q_predict(xq)
        qrep[k + "_24"] = accuracy(ql, v[1][sel])[1]
        qrep[k + "_24_rates_thr0.8"] = rates_at(ql, v[1][sel])
    report["quantized_test"] = qrep
    log("int8 test:", json.dumps(qrep))

    # ---------------- test vectors for the board self-test
    sel = np.where(parts["mrl"][4])[0]
    pick = [i for i in sel if mrl[1][i] == 0][:2] + [i for i in sel if mrl[1][i] == 1][:2]
    tv = eval_tensor(mrl[0][pick], None)
    tq = q_predict(tv)
    hdr = os.path.join(a.out, "eye_state_testvec.h")
    with open(hdr, "w") as f:
        f.write("// Generated by train_eye.py: 4 MRL test crops (2 open, 2 closed) and the int8 model logit.\n")
        f.write("#pragma once\n#include <stdint.h>\n#define EYE_TV_N 4\n#define EYE_TV_SIZE %d\n" % NET)
        f.write("static const int8_t EYE_TV_LABEL[EYE_TV_N] = {%s};\n" % ",".join(str(int(mrl[1][i])) for i in pick))
        f.write("static const float EYE_TV_LOGIT[EYE_TV_N] = {%s};\n" % ",".join("%.4ff" % v for v in tq))
        f.write("static const uint8_t EYE_TV_PIX[EYE_TV_N][EYE_TV_SIZE * EYE_TV_SIZE] = {\n")
        for t in tv:
            f.write("  {" + ",".join(str(int(round(v * 255))) for v in t.ravel()) + "},\n")
        f.write("};\n")
    report["espdl_bytes"] = os.path.getsize(espdl_path)
    with open(os.path.join(a.out, "report.json"), "w") as f:
        json.dump(report, f, indent=2)
    if a.firmware_models:
        os.makedirs(a.firmware_models, exist_ok=True)
        import shutil
        shutil.copy(espdl_path, os.path.join(a.firmware_models, "eye_state.espdl"))
        shutil.copy(hdr, os.path.join(a.firmware_models, "eye_state_testvec.h"))
        log("copied model to", a.firmware_models)
    log("TRAIN_DONE", json.dumps(report))


if __name__ == "__main__":
    main()
