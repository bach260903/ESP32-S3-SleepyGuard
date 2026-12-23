"""Feature 006, D-024: retrain the eye open/closed CNN (v2 size, 60k parameters) for drivers with glasses.

Problem measured on the board (2026-12-22, one person with glasses): looking straight ahead works, but with
the head turned or tilted open eyes are read as closed (p 0.4-0.8). The public training pictures have few
glasses and no turned heads. Two remedies, each measured on its own:
  * augmentation "g": drawn glasses (rims, bridge, temples, tinted and minifying lenses, light and monitor
    reflections) and the flattened look of a turned or tilted head, on the public pictures;
  * fine tuning with the labelled crops of this board's camera (tools/crops_from_log.py).

Steps (finished ones are kept in --out and skipped): public-only training with the old and the new
augmentation; both tested on every board run (they never saw one); fine tuning with one board run left
out, tested on that run; then the final model from the better start with all board runs, int8 .espdl.
The model that is on the board now is scored on the same crops from the p values in its own log.

Crop size: "d" is the rule until now, 0.80 x the eye distance. A turned head shortens the eye distance, so
the crop shrank to 13 px of the camera picture; "long" takes the longer of the eye distance and the distance
from the eye line to the mouth line / 1.05 (a tilted head shortens that one). The stored crops cover 1.5 x
the "d" crop, enough to cut the "long" one out of them, so both rules are tested on the same pictures.

Score on a board run, like the firmware works: mean p of both eyes; threshold = middle of the medians of
the first open and the first closed step (D-019); balanced accuracy over the later steps. AUC needs no
threshold. Glancing down is reported but neither trained nor scored: lids nearly cover the eyes.

Public pictures: MRL Eye (near-infrared, per person) and closed-open-eyes, from the cache of train_eye.py.
Outputs: report.json, eye_state_board.espdl, eye_state_board_testvec.h (public pictures only), cv_pred.npz
(numbers only). The model is not copied into the firmware."""
import argparse
import glob
import json
import math
import os
import random
import sys
import time

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
NET, BASE = 32, 48
MARGIN = BASE / NET
SKIP = ("xuong duoi",)  # steps left out of training and score (reported on their own)


def log(*a):
    print(time.strftime("%H:%M:%S"), *a, flush=True)


# ----------------------------------------------------------------------------- data
def load_public(data_dir):
    z = np.load(os.path.join(data_dir, "crops_v3_vga.npz"))
    subjects = sorted(set(z["ms"].tolist()))  # same split as train_eye.py: 4 persons val, 4 test
    random.Random(1).shuffle(subjects)
    val_s, test_s = set(subjects[:4]), set(subjects[4:8])
    ms = z["ms"]
    split = np.array([1 if s in val_s else 2 if s in test_s else 0 for s in ms.tolist()])
    h = z["hi"] % 10
    return {"mrl": {"x": z["mx"], "y": z["my"], "split": split, "glasses": z["mg"], "refl": z["mr"]},
            "hf": {"x": z["hx"], "y": z["hy"], "split": np.where(h == 0, 1, np.where(h == 1, 2, 0))}}


def longer_crops(x, em, ratio):
    """the 48 x 48 crops as if the side had been 0.8 * max(d, em / ratio): em in eye distances"""
    import torch
    import torch.nn.functional as F
    k = np.clip(np.where(em > 0, em, 1.0) / ratio, 1.0, MARGIN).astype(np.float32)
    th = torch.zeros(len(x), 2, 3)
    th[:, 0, 0] = th[:, 1, 1] = torch.from_numpy(k)
    grid = F.affine_grid(th, (len(x), 1, BASE, BASE), align_corners=False)
    y = F.grid_sample(torch.from_numpy(x).float().unsqueeze(1), grid, mode="bilinear", padding_mode="border",
                      align_corners=False)
    return y.squeeze(1).round().clamp(0, 255).numpy().astype(np.uint8), k


def load_board(folder, crop="d", ratio=1.05, settle=1.5, max_yaw=0.25):
    """settle: seconds left out at the start of each step, on top of the 1.5 s that the board leaves out itself, for
    the captures of 2026-12-22. Their steps were read from the screen: with a new pose the person first looked at the
    text, and closed the eyes (or took the pose) only about 3 s after the beep (p over time in the logs). In the
    schedule after that ("Trai: nham 1") nothing is read while measuring, and nothing more is left out.
    A closed step in which both eyes read wide open to the very end was not carried out: left out as well.
    turned: the head was turned further than max_yaw from the first open step. The firmware holds closures back there
    (D-030); such crops told open from closed no better than chance with every model so far."""
    runs = {}
    for f in sorted(glob.glob(os.path.join(folder, "*.npz"))):
        z = np.load(f, allow_pickle=False)
        if len(z["eye_x"]) == 0 or "eye_step" not in z.files:
            continue
        steps = z["steps"].tolist()
        skip = np.array([any(s in steps[i].lower() for s in SKIP) if i >= 0 else True for i in z["eye_step"]])
        wait = 0.0 if any(": nham" in s for s in steps) else settle
        early = np.zeros(len(skip), bool)
        for i in sorted(set(z["eye_step"].tolist())):
            m = z["eye_step"] == i
            early |= m & (z["eye_t"] < z["eye_t"][m].min() + 1000 * wait)
            late = m & ~early
            if late.any() and z["eye_y"][m].all() and np.mean(z["eye_p"][late] < 0.1) > 0.9:
                log("%s: step '%s' left out, both eyes read open until its end" % (os.path.basename(f), steps[i]))
                skip = skip | m
        skip = skip | early
        turned = np.zeros(len(skip), bool)
        if "eye_yaw" in z.files:
            yaw = z["eye_yaw"]
            first = next(i for i in sorted(set(z["eye_step"].tolist())) if (z["eye_y"][z["eye_step"] == i] == 0).all())
            turned = ~np.isnan(yaw) & (np.abs(yaw - np.nanmedian(yaw[z["eye_step"] == first])) > max_yaw)
        x = z["eye_x"]
        if crop == "long":
            x, k = longer_crops(x, z["eye_em"], ratio)
            log("%s: crop side grows on %.0f %% of the pictures, by %.2f there" % (
                os.path.basename(f), 100 * np.mean(k > 1.02), np.mean(k[k > 1.02]) if (k > 1.02).any() else 1))
        runs[os.path.splitext(os.path.basename(f))[0]] = {
            "x": x, "y": z["eye_y"].astype(np.int64), "t": z["eye_t"], "part": z["eye_part"],
            "step": z["eye_step"], "steps": steps, "skip": skip, "p_board": z["eye_p"], "turned": turned}
    return runs


# ----------------------------------------------------------------------------- augmentation
def draw_glasses(x):
    """B x 1 x 48 x 48 (0..1), eye in the middle, 40 px between the eyes: one lens of a pair of glasses"""
    import torch
    import torch.nn.functional as F
    B = x.shape[0]
    u = lambda lo, hi: torch.empty(B, 1, 1).uniform_(lo, hi)
    c = torch.arange(BASE, dtype=torch.float32) - (BASE - 1) / 2
    py, px = torch.meshgrid(c, c, indexing="ij")
    cx, cy = u(-5, 5), u(-3, 7)
    a, b, n, th = u(14, 22), u(10, 17), u(2.2, 6.0), u(-0.16, 0.16)
    X = (px - cx) * torch.cos(th) + (py - cy) * torch.sin(th)
    Y = -(px - cx) * torch.sin(th) + (py - cy) * torch.cos(th)
    r = ((X / a).abs() ** n + (Y / b).abs() ** n + 1e-9) ** (1 / n)
    inside = torch.sigmoid((1 - r) * torch.minimum(a, b) / 0.5)
    # minus lenses make the eye look smaller: sample further away from the lens centre
    m = u(1.0, 1.22)
    gx, gy = (cx + (px - cx) * m) / (BASE / 2), (cy + (py - cy) * m) / (BASE / 2)
    lens = F.grid_sample(x, torch.stack([gx, gy], -1), mode="bilinear", padding_mode="border",
                         align_corners=False).squeeze(1)
    veil = (torch.rand(B, 1, 1) < 0.4).float() * u(0, 0.35)
    lens = lens * u(0.7, 1.0) * (1 - veil) + veil * u(0.4, 1.0)
    # reflections: soft streaks and blobs of lamps, rectangles of windows and monitors
    for _ in range(2):
        on = (torch.rand(B, 1, 1) < 0.35).float()
        rx, ry, ang = cx + a * u(-0.8, 0.8), cy + b * u(-0.8, 0.8), u(-0.8, 0.8)
        U = (px - rx) * torch.cos(ang) + (py - ry) * torch.sin(ang)
        V = -(px - rx) * torch.sin(ang) + (py - ry) * torch.cos(ang)
        blob = torch.exp(-0.5 * ((U / u(1.5, 7)) ** 2 + (V / u(0.8, 3)) ** 2))
        rect = torch.sigmoid((1 - ((U / u(2, 9)).abs() ** 8 + (V / u(1.5, 6)).abs() ** 8 + 1e-9) ** 0.125) * 6)
        kind = (torch.rand(B, 1, 1) < 0.35).float()
        lens = lens + on * (kind * rect * u(0.1, 0.6) + (1 - kind) * blob * u(0.2, 1.0))
    y = x.squeeze(1) * (1 - inside) + lens.clamp(0, 1) * inside
    # rim, sometimes only the upper half, sometimes nearly invisible; bridge or temple towards one side
    t = u(0.8, 3.2)
    rim = torch.sigmoid((t / 2 - (r - 1).abs() * 0.5 * (a + b)) / 0.4)
    half = (torch.rand(B, 1, 1) < 0.2).float()
    rim = rim * (1 - half * torch.sigmoid((Y - 0.1 * b) / 0.7))
    side = torch.where(torch.rand(B, 1, 1) < 0.5, 1.0, -1.0)
    bar = torch.sigmoid((side * X - a) / 0.5) * torch.sigmoid((t / 2 - (Y + b * u(0.1, 0.7)).abs()) / 0.4)
    other = torch.sigmoid((-side * X - a) / 0.5) * torch.sigmoid((t / 2 - (Y + b * u(0.1, 0.7)).abs()) / 0.4)
    frame = torch.maximum(rim, torch.maximum(bar, other))
    val = torch.where(torch.rand(B, 1, 1) < 0.75, u(0.0, 0.25), u(0.5, 0.95))
    alpha = torch.where(torch.rand(B, 1, 1) < 0.12, u(0.1, 0.35), u(0.65, 1.0))
    y = y * (1 - frame * alpha) + val * frame * alpha
    return y.clamp(0, 1).unsqueeze(1)


def augment_g(x, p_glasses=0.5, strength=1.0):
    """B x 1 x 48 x 48 (0..1) -> B x 1 x 32 x 32 like the board camera; no python loop over the batch"""
    import torch
    import torch.nn.functional as F
    B = x.shape[0]
    g = torch.rand(B) < p_glasses
    if g.any():
        x = x.clone()
        x[g] = draw_glasses(x[g])
    k = 1.0 / MARGIN
    s = torch.empty(B).uniform_(1 - 0.2 * strength, 1 + 0.25 * strength) * k
    # turned head: the eye distance shrinks, so the crop is tighter up and down; tilted head: flatter eye
    sy = s * torch.empty(B).uniform_(1 - 0.30 * strength, 1 + 0.15 * strength)
    rot = torch.empty(B).uniform_(-14, 14) * strength * math.pi / 180
    tx = torch.empty(B).uniform_(-0.20, 0.20) * strength * 2 * k
    ty = torch.empty(B).uniform_(-0.20, 0.20) * strength * 2 * k
    flip = torch.where(torch.rand(B) < 0.5, -1.0, 1.0)
    cos, sin = torch.cos(rot), torch.sin(rot)
    theta = torch.stack([torch.stack([cos * s * flip, -sin * sy, tx], 1),
                         torch.stack([sin * s * flip, cos * sy, ty], 1)], 1)
    y = F.grid_sample(x, F.affine_grid(theta, (B, 1, NET, NET), align_corners=False), mode="bilinear",
                      padding_mode="border", align_corners=False)
    if random.random() < 0.6:  # the eye crop on the board is 15-30 camera pixels wide
        q = random.randint(12, 30)
        y = F.interpolate(F.interpolate(y, size=(q, q), mode="area"), size=(NET, NET), mode="bilinear",
                          align_corners=False)
    if random.random() < 0.3:
        y = F.avg_pool2d(F.pad(y, (1, 1, 1, 1), mode="replicate"), 3, stride=1)
    v = lambda lo, hi: torch.empty(B, 1, 1, 1).uniform_(lo, hi)
    ramp = torch.linspace(-1, 1, NET)
    y = y * (1 + v(-0.25, 0.25) * ramp.view(1, 1, 1, NET) + v(-0.25, 0.25) * ramp.view(1, 1, NET, 1))
    y = ((y - 0.5) * v(0.6, 1.4) + 0.5 + v(-0.2, 0.2)).clamp(0, 1) ** v(0.7, 1.5)
    return (y + torch.randn_like(y) * random.uniform(0.0, 0.05)).clamp(0, 1)


# ----------------------------------------------------------------------------- scores
def center(x):
    """N x 48 x 48 uint8 -> N x 1 x 32 x 32 (0..1): exactly the firmware crop"""
    import torch
    o = (BASE - NET) // 2
    return torch.from_numpy(x[:, o:o + NET, o:o + NET].astype(np.float32) / 255.0).unsqueeze(1)


def auc(p, y):
    order = np.argsort(p, kind="mergesort")
    ranks = np.empty(len(p))
    ps = np.asarray(p)[order]
    i = 0
    while i < len(ps):  # mean rank for ties
        j = i
        while j + 1 < len(ps) and ps[j + 1] == ps[i]:
            j += 1
        ranks[order[i:j + 1]] = (i + j) / 2 + 1
        i = j + 1
    n1, n0 = int((y == 1).sum()), int((y == 0).sum())
    return float((ranks[y == 1].sum() - n1 * (n1 + 1) / 2) / (n1 * n0)) if n1 and n0 else None


def score_run(run, p):
    """p: probability per crop. Both eyes of a frame are averaged like in the firmware."""
    frames = {}
    for i in np.where(p >= 0)[0]:
        frames.setdefault(int(run["t"][i]), []).append(i)
    fr = [(t, float(np.mean(p[ix])), int(run["y"][ix[0]]), int(run["step"][ix[0]]), bool(run["skip"][ix[0]]))
          for t, ix in sorted(frames.items()) if len(ix) == 2]
    P, Y, S, K = (np.array([f[i] for f in fr]) for i in (1, 2, 3, 4))
    cal = [next(s for s in sorted(set(S.tolist())) if (Y[S == s] == lab).all()) for lab in (0, 1)]
    mo, mc = (float(np.median(P[(S == c) & ~K])) for c in cal)
    thr = min(0.8, max(0.2, (mo + mc) / 2))
    use = ~K & (S != cal[0]) & (S != cal[1])
    op, cl = P[use & (Y == 0)], P[use & (Y == 1)]
    kept = lambda s: (S == s) & ~K if ((S == s) & ~K).any() else S == s
    per_step = {run["steps"][s]: [int(Y[S == s][0]), round(float(np.median(P[kept(s)])), 3),
                                  round(float(np.mean(P[kept(s)] >= thr)), 3)] for s in sorted(set(S.tolist()))}
    return {"thr": round(thr, 3), "cal_open": round(mo, 3), "cal_closed": round(mc, 3),
            "open_read_closed": round(float(np.mean(op >= thr)), 4), "closed_read_open": round(float(np.mean(cl < thr)), 4),
            "balanced": round(1 - (float(np.mean(op >= thr)) + float(np.mean(cl < thr))) / 2, 4),
            "auc": round(auc(P[use], Y[use]), 4), "frames": int(use.sum()), "steps": per_step}


def rule_score(run, p, rise=0.30, ahead=False):
    """like score_run with the threshold rule of D-027 (middle, at most `rise` above the open eyes):
    [open read closed, closed read open, balanced accuracy, AUC]. ahead: only frames with the head not turned"""
    frames = {}
    for i in np.where(p >= 0)[0]:
        frames.setdefault(int(run["t"][i]), []).append(i)
    ix = [v for _, v in sorted(frames.items()) if len(v) == 2]
    P = np.array([float(np.mean(p[v])) for v in ix])
    Y, S, K, T = (np.array([run[k][v[0]] for v in ix]) for k in ("y", "step", "skip", "turned"))
    cal = [next(s for s in sorted(set(S.tolist())) if (Y[S == s] == lab).all()) for lab in (0, 1)]
    mo, mc = (float(np.median(P[(S == c) & ~K])) for c in cal)
    thr = min(0.8, max(0.2, min((mo + mc) / 2, mo + rise)))
    use = ~K & (S != cal[0]) & (S != cal[1]) & (~T if ahead else True)
    fo, mi = float(np.mean(P[use & (Y == 0)] >= thr)), float(np.mean(P[use & (Y == 1)] < thr))
    return [round(fo, 3), round(mi, 3), round(1 - (fo + mi) / 2, 3), round(auc(P[use], Y[use]), 3)]


def short(r):
    return {k: r[k] for k in ("thr", "balanced", "auc", "open_read_closed", "closed_read_open")}


def personal(run, F, L, shrink=1.0):
    """What a calibration could learn beyond a threshold, from the same two calibration steps (first open, first
    closed): scores of the later steps as (balanced accuracy at the calibrated threshold, AUC).
      p         mean p of both eyes: what the firmware does today
      logit     mean logit of both eyes
      eye       each eye against its own open/closed middle (glasses hide the two eyes differently)
      lda       a linear direction on the 64 features of each eye, diagonal covariance, shrunk (few frames)
      mix25...  (1 - share) * eye + share * lda
    F: 64 features per crop, L: logit per crop."""
    frames = {}
    for i in range(len(L)):
        frames.setdefault(int(run["t"][i]), {})[int(run["part"][i])] = i
    fr = [(v[0], v[1]) for t, v in sorted(frames.items()) if 0 in v and 1 in v]
    A = np.array(fr)
    Y, S, K = run["y"][A[:, 0]], run["step"][A[:, 0]], run["skip"][A[:, 0]]
    cal = [next(q for q in sorted(set(S.tolist())) if (Y[S == q] == lab).all()) for lab in (0, 1)]
    o, c = np.where((S == cal[0]) & ~K)[0], np.where((S == cal[1]) & ~K)[0]
    use = ~K & (S != cal[0]) & (S != cal[1])
    sig = 1 / (1 + np.exp(-L))
    mid = lambda v: (np.median(v[o]) + np.median(v[c])) / 2
    LE, FE = L[A], F[A]  # frames x 2 eyes (x 64)
    sep = LE[c].mean(0) - LE[o].mean(0)
    eye = (LE - (LE[c].mean(0) + LE[o].mean(0)) / 2).sum(1) / max(0.5, float(sep.clip(0).sum()) / 2)
    z = 0
    for e in (0, 1):
        mo, mc = FE[o, e].mean(0), FE[c, e].mean(0)
        v = (FE[o, e].var(0) * len(o) + FE[c, e].var(0) * len(c)) / (len(o) + len(c))
        d = (mc - mo) / (v + shrink * v.mean() + 1e-9)
        z = z + (FE[:, e] - (mo + mc) / 2) @ d / max(1e-9, float(d @ (mc - mo)) / 2) / 2
    scores = {"p": sig[A].mean(1), "logit": LE.mean(1), "eye": eye, "lda": z}
    for share in (0.25, 0.5, 0.75):
        scores["mix%d" % (100 * share)] = (1 - share) * eye + share * z
    out = {}
    for k, v in scores.items():
        op, cl = v[use & (Y == 0)], v[use & (Y == 1)]
        out[k] = [round(float((np.mean(op < mid(v)) + np.mean(cl >= mid(v))) / 2), 4), round(auc(v[use], Y[use]), 4)]
    return out


# ----------------------------------------------------------------------------- main
def main():
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(encoding="utf-8", errors="replace")
        except Exception:
            pass
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", required=True)
    ap.add_argument("--data-dir", required=True, help="folder with crops_v3_vga.npz (build/eye-train/data)")
    ap.add_argument("--board", required=True, help="folder with the board crop .npz files")
    ap.add_argument("--train-eye", default=os.path.join(HERE, "..", "..", "003-face-eye", "training"),
                    help="folder of train_eye.py (model and the old augmentation)")
    ap.add_argument("--epochs", type=int, default=40)
    ap.add_argument("--steps", type=int, default=800)
    ap.add_argument("--ft-epochs", type=int, default=10)
    ap.add_argument("--ft-steps", type=int, default=250)
    ap.add_argument("--batch", type=int, default=256)
    ap.add_argument("--augs", default="old,g")
    ap.add_argument("--crops", default="d,long")
    ap.add_argument("--max-yaw", type=float, default=0.25, help="head turned further than this: see load_board")
    ap.add_argument("--study", type=int, default=0, help="seeds: compare ways of fine tuning on the unseen runs (g/d), "
                    "then the final model from the best one with that many seeds, their weights averaged")
    ap.add_argument("--settle", type=float, default=1.5, help="more seconds to leave out at the start of each step")
    ap.add_argument("--ratio", type=float, default=1.05, help="eye line to mouth line / eye distance, head straight")
    a = ap.parse_args()
    sys.path.insert(0, a.train_eye)
    import train_eye  # build_model, augment (old)
    import torch
    os.makedirs(a.out, exist_ok=True)
    torch.set_num_threads(max(1, os.cpu_count() or 1))
    pub = load_public(a.data_dir)
    by_crop = {c: load_board(a.board, c, a.ratio, a.settle, a.max_yaw) for c in a.crops.split(",")}
    runs = next(iter(by_crop.values()))
    for k, v in runs.items():
        use = ~v["skip"]
        log("board run %s: %d eye crops (closed %d), left out %d" % (k, len(v["y"]), int(v["y"][use].sum()), int(v["skip"].sum())))
    assert len(runs) >= 2, "two board runs or more are needed for the test on an unseen run"
    report = {"params": None, "board_now": {k: score_run(v, v["p_board"]) for k, v in runs.items()}, "public_only": {},
              "left_out": {}}
    for k, r in report["board_now"].items():
        log("model on the board now, %s: %s" % (k, short(r)))

    tr = {k: (torch.from_numpy(v["x"][v["split"] == 0]), torch.from_numpy(v["y"][v["split"] == 0].astype(np.float32)))
          for k, v in pub.items()}
    m0 = pub["mrl"]["split"] == 0
    w = {"mrl": torch.from_numpy(np.where(pub["mrl"]["glasses"][m0] == 1, 4.0, 1.0)
                                 * np.where(pub["mrl"]["refl"][m0] >= 1, 1.5, 1.0)).double(),
         "hf": torch.ones(len(tr["hf"][1])).double()}

    def predict(model, x, bs=1024):
        model.eval()
        with torch.no_grad():
            out = [torch.sigmoid(model(center(x[i:i + bs]))).squeeze(1).numpy() for i in range(0, len(x), bs)]
        return np.concatenate(out) if out else np.zeros(0)

    def public_eval(model, split):
        res = {}
        for k, v in pub.items():
            s = v["split"] == split
            p = predict(model, v["x"][s])
            y = v["y"][s]
            res[k] = round(float(np.mean([np.mean((p >= 0.5)[y == c] == c) for c in (0, 1)])), 4)
            if k == "mrl":
                g = v["glasses"][s] == 1
                res["mrl_glasses"] = round(float(np.mean([np.mean((p[g] >= 0.5)[y[g] == c] == c) for c in (0, 1)])), 4)
        return res

    def batch(names, n, aug):
        xb, yb = [], []
        for k in names:
            X, Y = tr[k]
            i = torch.multinomial(w[k], n // len(names), replacement=True)
            xb.append(X[i])
            yb.append(Y[i])
        x = torch.cat(xb).float().div_(255).unsqueeze(1)
        return (train_eye.augment(x) if aug == "old" else augment_g(x)), torch.cat(yb)

    def features(model, x, bs=1024):
        model.eval()
        f, g = [], []
        with torch.no_grad():
            for i in range(0, len(x), bs):
                h = model.pool(model.features(center(x[i:i + bs]))).flatten(1)
                f.append(h.numpy())
                g.append(model.head(h).squeeze(1).numpy())
        return np.concatenate(f), np.concatenate(g)

    lossf = torch.nn.BCEWithLogitsLoss()

    def fit(model, epochs, steps, lr, make, val, tag, n_pairs=0):
        """n_pairs: the last so many pictures of a batch are pairs of eyes: loss on the mean of the two outputs too"""
        opt = torch.optim.AdamW(model.parameters(), lr=lr, weight_decay=1e-4)
        sched = torch.optim.lr_scheduler.OneCycleLR(opt, max_lr=lr, total_steps=epochs * steps)
        best, state = -1.0, None
        for ep in range(epochs):
            model.train()
            t0, tot = time.time(), 0.0
            for _ in range(steps):
                x, y = make()
                z, y = model(x).squeeze(1), y * 0.95 + 0.025
                loss = lossf(z, y)
                if n_pairs:
                    loss = 0.5 * loss + 0.5 * lossf(z[-n_pairs:].view(-1, 2).mean(1), y[-n_pairs:].view(-1, 2)[:, 0])
                opt.zero_grad()
                loss.backward()
                opt.step()
                sched.step()
                tot += loss.item()
            sc, txt = val(model)
            if ep % 5 == 4 or ep == 0 or ep == epochs - 1:
                log("%s epoch %d/%d loss %.4f val %.4f %s %.0fs" % (tag, ep + 1, epochs, tot / steps, sc, txt, time.time() - t0))
            if sc >= best:
                best, state = sc, {k: v.clone() for k, v in model.state_dict().items()}
        model.load_state_dict(state)
        return model

    def export(model, runs):
        torch.save(model.state_dict(), os.path.join(a.out, "final.pt"))
        report["final_public_test"] = public_eval(model, 2)
        report["final_board_seen"] = {k: short(score_run(v, predict(model, v["x"]))) for k, v in runs.items()}
        log("final: public test", report["final_public_test"], "board (seen in training)", report["final_board_seen"])

        onnx_path = os.path.join(a.out, "eye_state_board.onnx")
        model.eval()
        kw = dict(opset_version=13, input_names=["input"], output_names=["logit"], do_constant_folding=True)
        dummy = torch.zeros(1, 1, NET, NET)
        try:
            torch.onnx.export(model, dummy, onnx_path, dynamo=False, **kw)
        except TypeError:
            torch.onnx.export(model, dummy, onnx_path, **kw)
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
        rng = np.random.default_rng(0)
        cal = [v["x"][rng.permutation(np.where(v["split"] == 0)[0])[:384]] for v in pub.values()]
        cal += [v["x"][rng.permutation(len(v["x"]))[:192]] for v in runs.values()]
        loader = torch.utils.data.DataLoader(center(np.concatenate(cal)), batch_size=32, shuffle=True)
        espdl = os.path.join(a.out, "eye_state_board.espdl")
        graph = espdl_quantize_onnx(
            onnx_import_file=onnx_path, espdl_export_file=espdl, calib_dataloader=loader, calib_steps=32,
            input_shape=[1, 1, NET, NET], target="esp32s3", num_of_bits=8, collate_fn=lambda b: b.to("cpu"),
            setting=QuantizationSettingFactory.espdl_setting(), device="cpu", error_report=True, skip_export=False,
            export_test_values=False, verbose=0)
        ex = TorchExecutor(graph=graph, device="cpu")

        def q_logit(x):
            t = center(x)
            with torch.no_grad():
                return np.concatenate([ex(t[i:i + 1])[0].reshape(-1).cpu().numpy() for i in range(len(t))])

        sig = lambda v: 1 / (1 + np.exp(-v))
        q = {}
        for k, v in pub.items():
            i = rng.permutation(np.where(v["split"] == 2)[0])[:1500]
            p, y = sig(q_logit(v["x"][i])), v["y"][i]
            q[k] = round(float(np.mean([np.mean((p >= 0.5)[y == c] == c) for c in (0, 1)])), 4)
        for k, v in runs.items():
            p = sig(q_logit(v["x"]))
            q[k] = short(score_run(v, p))
            q[k]["max_diff_float"] = round(float(np.abs(p - predict(model, v["x"])).max()), 3)
        report["int8"] = q
        log("int8:", json.dumps(q))

        mr = pub["mrl"]
        te = np.where(mr["split"] == 2)[0]
        pick4 = [i for i in te if mr["y"][i] == 0][:2] + [i for i in te if mr["y"][i] == 1][:2]
        tq = q_logit(mr["x"][pick4])
        with open(os.path.join(a.out, "eye_state_board_testvec.h"), "w") as f:
            f.write("// Generated by train_eye_board.py: 4 MRL test crops (2 open, 2 closed) and the int8 model logit.\n")
            f.write("#pragma once\n#include <stdint.h>\n#define EYE_TV_N 4\n#define EYE_TV_SIZE %d\n" % NET)
            f.write("static const int8_t EYE_TV_LABEL[EYE_TV_N] = {%s};\n" % ",".join(str(int(mr["y"][i])) for i in pick4))
            f.write("static const float EYE_TV_LOGIT[EYE_TV_N] = {%s};\n" % ",".join("%.4ff" % v for v in tq))
            f.write("static const uint8_t EYE_TV_PIX[EYE_TV_N][EYE_TV_SIZE * EYE_TV_SIZE] = {\n")
            for t in center(mr["x"][pick4]).numpy():
                f.write("  {" + ",".join(str(int(round(v * 255))) for v in t.ravel()) + "},\n")
            f.write("};\n")
        report["espdl_bytes"] = os.path.getsize(espdl)
        with open(os.path.join(a.out, "report.json"), "w") as f:
            json.dump(report, f, indent=1)
        log("TRAIN_DONE")

    # ---------------- public pictures only, tested on the board runs that it never saw
    def pub_val(model):
        r = public_eval(model, 1)
        return (r["mrl"] + r["hf"]) / 2, r

    for aug in a.augs.split(","):
        path = os.path.join(a.out, "public_%s.pt" % aug)
        torch.manual_seed(0)
        random.seed(0)
        model = train_eye.build_model("v2")
        report["params"] = sum(p.numel() for p in model.parameters())
        if os.path.exists(path):
            model.load_state_dict(torch.load(path))
            log("have", path)
        else:
            fit(model, a.epochs, a.steps, 3e-3, lambda: batch(["mrl", "hf"], a.batch, aug), pub_val, "public/" + aug)
            torch.save(model.state_dict(), path)
        r = {"public_test": public_eval(model, 2)}
        for c, rr in by_crop.items():
            for k, v in rr.items():
                r["%s|%s" % (c, k)] = score_run(v, predict(model, v["x"]))
                log("public/%s crop %-4s on %s: %s" % (aug, c, k, short(r["%s|%s" % (c, k)])))
                r["%s|%s" % (c, k)]["personal"] = personal(v, *features(model, v["x"]))
                log("   personal calibration:", r["%s|%s" % (c, k)]["personal"])
        log("public/%s public test: %s" % (aug, r["public_test"]))
        report["public_only"][aug] = r

    # ---------------- fine tuning: half public, half board crops (as many open as closed)
    def tune(aug, runs, names, tag, seed=1, ahead=False, pairs=False):
        """ahead: without the crops of turned heads; pairs: both eyes of a picture together, the loss also on the mean
        of their two outputs, so that an eye hidden by the frame or a reflection may stay undecided"""
        torch.manual_seed(seed)
        random.seed(seed)
        model = train_eye.build_model("v2")
        model.load_state_dict(torch.load(os.path.join(a.out, "public_%s.pt" % aug)))
        pools = []
        for lab in (0, 1):
            keep = [(runs[k]["y"] == lab) & ~runs[k]["skip"] & ~(runs[k]["turned"] & ahead) for k in names]
            pools.append(torch.from_numpy(np.concatenate([runs[k]["x"][m] for k, m in zip(names, keep)])))
        twos = []
        for lab in (0, 1):
            both = []
            for k in names:
                r, by = runs[k], {}
                for i in np.where((r["y"] == lab) & ~r["skip"] & ~(r["turned"] & ahead))[0]:
                    by.setdefault(int(r["t"][i]), {})[int(r["part"][i])] = i
                both += [r["x"][[v[0], v[1]]] for v in by.values() if 0 in v and 1 in v]
            twos.append(torch.from_numpy(np.stack(both)))

        def make():
            xp, yp = batch(["mrl", "hf"], a.batch // 2, "g" if aug == "g" else "old")
            q = a.batch // 4
            if pairs:
                xb = torch.cat([t[torch.randint(0, len(t), (q // 2,))].flatten(0, 1) for t in twos])
                xb = xb.float().div_(255).unsqueeze(1)
            else:
                xb = torch.cat([p[torch.randint(0, len(p), (q,))] for p in pools]).float().div_(255).unsqueeze(1)
            # real glasses are in the picture already: draw others only now and then, gentler geometry
            xb = augment_g(xb, p_glasses=0.15, strength=0.6)
            return torch.cat([xp, xb]), torch.cat([yp, torch.zeros(q), torch.ones(q)])

        # the last epochs of the falling learning rate are taken: no board picture is used for choosing
        n_board = 2 * (a.batch // 4) if pairs else 0
        return fit(model, a.ft_epochs, a.ft_steps, 6e-4, make, lambda m: (0.0, ""), tag, n_board)

    def soup(models):
        """one model whose weights are the mean of the given ones (all tuned from the same start): no extra time on
        the board"""
        out = train_eye.build_model("v2")
        sds = [m.state_dict() for m in models]
        out.load_state_dict({k: (sum(s[k].float() for s in sds) / len(sds)).to(sds[0][k].dtype) for k in sds[0]})
        return out

    def both_ways(model, x):
        return (predict(model, x) + predict(model, x[:, :, ::-1].copy())) / 2  # the crop and its mirror image

    if a.study:
        rr = by_crop["d"]
        ways = {"as before": {}, "ahead": {"ahead": True}, "ahead+pairs": {"ahead": True, "pairs": True}}
        report["study"] = {"board now": {k: [rule_score(v, v["p_board"], 9), rule_score(v, v["p_board"], 9, True)]
                                         for k, v in rr.items()}}
        log("study, [open read closed, closed read open, balanced, AUC] of all pictures | with the head ahead")
        for k, v in rr.items():
            log("  board now       %s %s | %s" % (k, *report["study"]["board now"][k]))
        for way, kw in ways.items():
            report["study"][way] = {}
            for held in rr:
                ms = [tune("g", rr, [k for k in rr if k != held], "study/%s/%d without %s" % (way, s, held), seed=s, **kw)
                      for s in range(1, a.study + 1)]
                ps = [predict(m, rr[held]["x"]) for m in ms]
                one = soup(ms)
                tests = {"one model (mean of the scores)": None, "mean of p": np.mean(ps, 0), "mean of the weights": predict(one, rr[held]["x"]),
                         "mean of the weights, mirrored too": both_ways(one, rr[held]["x"])}
                res = {}
                for name, p in tests.items():
                    f = (lambda ah: [round(float(v), 3) for v in np.mean([rule_score(rr[held], q, ahead=ah) for q in ps], 0)]) \
                        if p is None else (lambda ah: rule_score(rr[held], p, ahead=ah))
                    res[name] = [f(False), f(True)]
                    log("  %-12s %s %-34s %s | %s" % (way, held, name, *res[name]))
                res["public_test"] = public_eval(one, 2)
                log("  %-12s %s public %s" % (way, held, res["public_test"]))
                report["study"][way][held] = res
        rate = {w: float(np.mean([sum(r["mean of the weights"][1][2:]) for r in v.values()])) for w, v in report["study"].items()
                if w != "board now"}
        best = max(rate, key=rate.get)
        report["study"]["picked"] = best
        log("study:", {k: round(v / 2, 3) for k, v in rate.items()}, "-> final from", best)
        model = soup([tune("g", rr, list(rr), "final/%s/%d" % (best, s), seed=s, **ways[best]) for s in range(1, a.study + 1)])
        export(model, rr)
        return

    preds = {}
    for aug in a.augs.split(","):
        for c, rr in by_crop.items():
            name = "%s/%s" % (aug, c)
            report["left_out"][name] = {}
            for held in rr:
                others = [k for k in rr if k != held]
                model = tune(aug, rr, others, "tune/%s without %s" % (name, held))
                p = predict(model, rr[held]["x"])
                preds["%s__%s__%s" % (aug, c, held)] = p
                r = score_run(rr[held], p)
                r["public_test"] = public_eval(model, 2)
                report["left_out"][name][held] = r
                log("tuned/%s, unseen run %s: %s public %s" % (name, held, short(r), r["public_test"]))
                r["personal"] = personal(rr[held], *features(model, rr[held]["x"]))
                log("   personal calibration:", r["personal"])
    np.savez_compressed(os.path.join(a.out, "cv_pred.npz"), **preds)
    mean = {n: (float(np.mean([r["balanced"] for r in rr.values()])), float(np.mean([r["auc"] for r in rr.values()])))
            for n, rr in report["left_out"].items()}
    pick = max(mean, key=lambda n: sum(mean[n]))
    report["picked"], report["mean_unseen"] = pick, mean
    keys = list(next(iter(next(iter(report["left_out"].values())).values()))["personal"])
    report["personal_mean"] = {n: {k: [round(float(np.mean([r["personal"][k][j] for r in rr.values()])), 4) for j in (0, 1)]
                                   for k in keys} for n, rr in report["left_out"].items()}
    for n, v in report["personal_mean"].items():
        log("personal calibration, mean of the unseen runs, %s: %s" % (n, v))
    for n, rr in report["left_out"].items():
        for k, r in rr.items():
            log("steps of the unseen run, %s %s: %s" % (n, k, {q[:24]: v for q, v in r["steps"].items()}))
    log("mean balanced accuracy and AUC on unseen runs:", {k: [round(x, 4) for x in v] for k, v in mean.items()},
        "-> final from", pick)

    # ---------------- final model: every board run
    paug, pcrop = pick.split("/")
    runs = by_crop[pcrop]
    model = tune(paug, runs, list(runs), "final/" + pick)
    export(model, runs)


if __name__ == "__main__":
    main()
