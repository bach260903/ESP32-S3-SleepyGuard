"""Feature 006: train the small yawn CNN for the ESP32-S3 and export it as int8 .espdl (esp-ppq).

Input of the model: 1 x 32 x 32 grey mouth crop, made like the firmware does it (crop_gray.hpp, centre
0.25 eye distances below the mouth corners, side 1.3 eye distances, rotated with the eye line). Output:
one logit, sigmoid = probability "yawning (mouth wide open)". Same size as the eye CNN v2.

Data: <out>/crops/*.npz from mouth_data.py (hf, coe, and yawdd when the videos are there) and, with
--board, the labelled crops of this board's camera (tools/crops_from_log.py, D-024). Every source is split
by person or picture, so nothing that was trained on is tested. Outputs in <out>: mouth_yawn.espdl,
mouth_yawn_testvec.h, report.json, preview_<source>.png."""
import argparse
import glob
import hashlib
import json
import math
import os
import random
import sys
import time

import numpy as np

NET = 32
BASE = 48
MARGIN = BASE / NET
ON_THR = 0.6  # YAWN_ON_THR in main/bringup_config.h
# share of each training batch per source (those that are there; scaled to the batch)
SHARE = {"yawdd": 4.0, "hf": 3.0, "coe": 1.0, "board": 2.0}


def log(*a):
    print(time.strftime("%H:%M:%S"), *a, flush=True)


def split_of(groups, seed=0):
    """0 train, 1 val, 2 test per crop; a group (person, picture) is never in two of them. Few groups
    (persons): a shuffled 5/1/1 share; many (pictures): by hash, so new pictures do not move old ones."""
    names = sorted(set(groups.tolist()))
    if len(names) < 500:
        random.Random(seed).shuffle(names)
        n = max(1, len(names) // 7)
        where = {g: (2 if i < n else 1 if i < 2 * n else 0) for i, g in enumerate(names)}
    else:
        h = {g: int(hashlib.md5(g.encode()).hexdigest(), 16) % 100 for g in names}
        where = {g: (2 if v < 15 else 1 if v < 30 else 0) for g, v in h.items()}
    return np.array([where[g] for g in groups.tolist()])


def load_public(out):
    src = {}
    for f in sorted(glob.glob(os.path.join(out, "crops", "*.npz"))):
        z = np.load(f, allow_pickle=False)
        if len(z["x"]):
            src[os.path.splitext(os.path.basename(f))[0]] = {
                "x": z["x"], "y": z["y"], "split": split_of(z["group"]), "kind": z["kind"]}
    return src


def load_board(board_dir):
    """D-024 mouth crops from this board's camera. Y = mouth held wide open, O/C/T/S = not a yawn. Split:
    whole runs when there are 3 or more, else blocks of 15 s: of every 7, 5 train, 1 val, 1 test."""
    xs, ys, gs, rs, ks = [], [], [], [], []
    for i, f in enumerate(sorted(glob.glob(os.path.join(board_dir, "*.npz")))):
        z = np.load(f)
        if len(z["mouth_x"]) == 0:
            continue
        xs.append(z["mouth_x"])
        ys.append(z["mouth_y"].astype(np.int64))
        gs.append(i * 100000 + z["mouth_t"] // 15000)
        rs.append(np.full(len(z["mouth_x"]), i))
        ks.append(np.where(z["mouth_lab"] == "T", "talk", "board"))
    if not xs:
        return None
    x, y, g, r = np.concatenate(xs), np.concatenate(ys), np.concatenate(gs), np.concatenate(rs)
    ur = sorted(set(r.tolist()))
    if len(ur) >= 3:
        split = np.where(r == ur[-1], 2, np.where(r == ur[-2], 1, 0))
    else:
        order = {b: k for k, b in enumerate(sorted(set(g.tolist())))}
        k = np.array([order[b] % 7 for b in g.tolist()])
        split = np.where(k == 6, 2, np.where(k == 5, 1, 0))
    return {"x": x, "y": y, "split": split, "kind": np.concatenate(ks)}


def save_grid(path, imgs, labels, n=64):
    import cv2
    pos, neg = np.where(labels == 1)[0], np.where(labels == 0)[0]
    pick = [np.random.permutation(p)[: n // 2] for p in (pos, neg)]
    tiles = []
    for p in pick:
        t = [imgs[i] for i in p] + [np.zeros((BASE, BASE), np.uint8)] * (n // 2 - len(p))
        tiles += [np.hstack(t[i:i + 8]) for i in range(0, n // 2, 8)]
    # upper half yawns, lower half not
    ok, buf = cv2.imencode(".png", cv2.resize(np.vstack(tiles), None, fx=2, fy=2, interpolation=cv2.INTER_NEAREST))
    if ok:
        buf.tofile(path)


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
    """N x 48 x 48 uint8 -> N x 1 x 32 x 32 (0..1): exactly the firmware crop"""
    import torch
    o = (BASE - NET) // 2
    return torch.from_numpy(x[:, o:o + NET, o:o + NET].astype(np.float32) / 255.0).unsqueeze(1)


def augment(x):
    """B x 1 x 48 x 48 -> B x 1 x 32 x 32: zoom +-15 %, shift +-10 %, roll +-10 deg, flip, low resolution, blur,
    gamma, contrast, brightness, a shadow gradient, noise (small dim faces from the board camera)"""
    import torch
    import torch.nn.functional as F
    B = x.shape[0]
    s = (1.0 / MARGIN) * torch.empty(B).uniform_(0.85, 1.15)
    r = torch.empty(B).uniform_(-10, 10) * math.pi / 180
    th = torch.zeros(B, 2, 3)
    th[:, 0, 0] = s * torch.cos(r)
    th[:, 0, 1] = -s * torch.sin(r)
    th[:, 1, 0] = s * torch.sin(r)
    th[:, 1, 1] = s * torch.cos(r)
    th[:, :, 2] = torch.empty(B, 2).uniform_(-0.2, 0.2) / MARGIN
    flip = torch.rand(B) < 0.5
    th[flip, 0, 0] *= -1
    th[flip, 1, 0] *= -1
    grid = F.affine_grid(th, (B, 1, NET, NET), align_corners=False)
    y = F.grid_sample(x, grid, mode="bilinear", padding_mode="border", align_corners=False)
    low = torch.rand(B) < 0.5
    if low.any():
        k = random.choice([12, 16, 20, 24])
        y[low] = F.interpolate(F.interpolate(y[low], size=(k, k), mode="area"), size=(NET, NET), mode="bilinear",
                               align_corners=False)
    blur = torch.rand(B) < 0.2
    if blur.any():
        y[blur] = F.avg_pool2d(F.pad(y[blur], (1, 1, 1, 1), mode="replicate"), 3, stride=1)
    y = y.clamp(1e-4, 1) ** torch.empty(B, 1, 1, 1).uniform_(0.6, 1.6)
    ramp = torch.linspace(-1, 1, NET)
    y = y * (1 + torch.empty(B, 1, 1, 1).uniform_(-0.3, 0.3) * ramp.view(1, 1, 1, NET)
             + torch.empty(B, 1, 1, 1).uniform_(-0.2, 0.2) * ramp.view(1, 1, NET, 1))
    m = y.mean(dim=(2, 3), keepdim=True)
    y = (y - m) * torch.empty(B, 1, 1, 1).uniform_(0.6, 1.3) + m + torch.empty(B, 1, 1, 1).uniform_(-0.15, 0.15)
    y = y + torch.randn_like(y) * torch.empty(B, 1, 1, 1).uniform_(0, 0.05)
    return y.clamp(0, 1)


def rates(logits, y, thr=ON_THR):
    p = 1 / (1 + np.exp(-logits))
    pos, neg = y == 1, y == 0
    r = {"n_yawn": int(pos.sum()), "n_not": int(neg.sum())}
    r["yawn_seen"] = round(float(np.mean(p[pos] >= thr)), 4) if pos.any() else None
    r["not_yawn_ok"] = round(float(np.mean(p[neg] < thr)), 4) if neg.any() else None
    return r


def score_of(per_source):
    """mean yawn recall and mean specificity over the sources, averaged: one source cannot dominate"""
    a = [r["yawn_seen"] for r in per_source.values() if r["yawn_seen"] is not None]
    b = [r["not_yawn_ok"] for r in per_source.values() if r["not_yawn_ok"] is not None]
    return (np.mean(a) + np.mean(b)) / 2 if a and b else None


def main():
    for stream in (sys.stdout, sys.stderr):  # esp-ppq prints non-ASCII tables; Windows console is cp1252
        try:
            stream.reconfigure(encoding="utf-8", errors="replace")
        except Exception:
            pass
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", required=True)
    ap.add_argument("--epochs", type=int, default=40)
    ap.add_argument("--steps", type=int, default=150, help="batches per epoch")
    ap.add_argument("--batch", type=int, default=256)
    ap.add_argument("--firmware-models", default="")
    ap.add_argument("--board", default="", help="D-024: folder of board crop .npz files (tools/crops_from_log.py)")
    a = ap.parse_args()
    random.seed(0)
    np.random.seed(0)
    src = load_public(a.out)
    board = load_board(a.board) if a.board else None
    if board:
        src["board"] = board
    for k, v in src.items():
        log("source %-6s crops %6d yawn %5d  train/val/test %s" % (
            k, len(v["y"]), int(v["y"].sum()), [int((v["split"] == i).sum()) for i in range(3)]))
        save_grid(os.path.join(a.out, "preview_%s.png" % k), v["x"], v["y"])
    n_pos = sum(int(((v["y"] == 1) & (v["split"] == 0)).sum()) for v in src.values())
    if n_pos < 200:
        log("FAILED: only %d yawn crops to train on (mouth_data.py makes them)" % n_pos)
        sys.exit(2)

    import torch
    torch.manual_seed(0)
    torch.set_num_threads(max(1, os.cpu_count() or 1))
    tot_share = sum(SHARE.get(k, 1.0) for k in src)
    pools = []  # (tensor x, y value, how many per batch)
    for k, v in src.items():
        quota = a.batch * SHARE.get(k, 1.0) / tot_share
        has_pos = bool(((v["y"] == 1) & (v["split"] == 0)).any())
        for lab in (0, 1):
            sel = (v["y"] == lab) & (v["split"] == 0)
            if sel.any():
                pools.append((torch.from_numpy(v["x"][sel]), lab, max(1, int(round(quota / (2 if has_pos else 1))))))
    model = build_model()
    nparams = sum(p.numel() for p in model.parameters())
    opt = torch.optim.AdamW(model.parameters(), lr=3e-3, weight_decay=1e-4)
    sched = torch.optim.lr_scheduler.OneCycleLR(opt, max_lr=3e-3, total_steps=a.epochs * a.steps)
    lossf = torch.nn.BCEWithLogitsLoss()

    def predict(x):
        model.eval()
        with torch.no_grad():
            out = [model(center(x[i:i + 1024])).squeeze(1).numpy() for i in range(0, len(x), 1024)]
        model.train()
        return np.concatenate(out) if out else np.zeros(0)

    def evaluate(split, fn):
        return {k: rates(fn(v["x"][v["split"] == split]), v["y"][v["split"] == split])
                for k, v in src.items() if (v["split"] == split).any()}

    best, best_state, t0 = -1.0, None, time.time()
    for ep in range(a.epochs):
        tot = 0.0
        for _ in range(a.steps):
            xb = torch.cat([p[torch.randint(0, len(p), (n,))] for p, _, n in pools]).float().div_(255).unsqueeze(1)
            yb = torch.cat([torch.full((n,), float(lab)) for _, lab, n in pools])
            loss = lossf(model(augment(xb)).squeeze(1), yb * 0.95 + 0.025)
            opt.zero_grad()
            loss.backward()
            opt.step()
            sched.step()
            tot += loss.item()
        val = evaluate(1, predict)
        sc = score_of(val)
        log("epoch %d/%d loss %.4f val score %.4f %s %.0fs" % (
            ep + 1, a.epochs, tot / a.steps, sc if sc is not None else -1,
            {k: (r["yawn_seen"], r["not_yawn_ok"]) for k, r in val.items()}, time.time() - t0))
        if sc is not None and sc >= best:
            best = sc
            best_state = {k: v.clone() for k, v in model.state_dict().items()}
    if best_state:
        model.load_state_dict(best_state)
    report = {"params": nparams, "threshold": ON_THR, "best_val": best,
              "sources": {k: [int((v["split"] == i).sum()) for i in range(3)] for k, v in src.items()},
              "float_test": evaluate(2, predict)}
    for k, v in src.items():  # talking is the hard "not a yawn"
        sel = (v["split"] == 2) & (v["kind"] == "talk")
        if sel.any():
            report["float_test"][k]["talking_ok"] = rates(predict(v["x"][sel]), v["y"][sel])["not_yawn_ok"]
    log("float test:", json.dumps(report["float_test"]))

    # ---------------- ONNX and int8 .espdl
    onnx_path = os.path.join(a.out, "mouth_yawn.onnx")
    model.eval()
    dummy = torch.zeros(1, 1, NET, NET)
    kw = dict(opset_version=13, input_names=["input"], output_names=["logit"], do_constant_folding=True)
    try:
        torch.onnx.export(model, dummy, onnx_path, dynamo=False, **kw)
    except TypeError:  # torch < 2.5 has no `dynamo` argument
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
    cal = [p[torch.randperm(len(p))[: 1024 // len(pools)]].numpy() for p, _, _ in pools]
    loader = torch.utils.data.DataLoader(center(np.concatenate(cal)), batch_size=32, shuffle=True)
    espdl_path = os.path.join(a.out, "mouth_yawn.espdl")
    graph = espdl_quantize_onnx(
        onnx_import_file=onnx_path, espdl_export_file=espdl_path, calib_dataloader=loader, calib_steps=32,
        input_shape=[1, 1, NET, NET], target="esp32s3", num_of_bits=8, collate_fn=lambda b: b.to("cpu"),
        setting=QuantizationSettingFactory.espdl_setting(), device="cpu", error_report=True, skip_export=False,
        export_test_values=False, verbose=0)
    ex = TorchExecutor(graph=graph, device="cpu")

    def q_raw(t):
        with torch.no_grad():
            return np.concatenate([ex(t[i:i + 1])[0].reshape(-1).cpu().numpy() for i in range(len(t))])

    def q_predict(x):
        return q_raw(center(x[:2000])) if len(x) else np.zeros(0)

    def q_eval():
        res = {}
        for k, v in src.items():
            sel = np.where(v["split"] == 2)[0]
            if len(sel):
                sel = np.random.default_rng(0).permutation(sel)[:2000]
                res[k] = rates(q_predict(v["x"][sel]), v["y"][sel])
        return res

    report["int8_test"] = q_eval()
    log("int8 test:", json.dumps(report["int8_test"]))
    # ---------------- test vectors for the board self-test: public pictures only, never board crops (D-024)
    pub = next(v for k, v in src.items() if k != "board" and ((v["y"] == 1) & (v["split"] == 2)).any())
    te = np.where(pub["split"] == 2)[0]
    pick = [i for i in te if pub["y"][i] == 0][:2] + [i for i in te if pub["y"][i] == 1][:2]
    tv = center(pub["x"][pick])
    tq = q_raw(tv)
    hdr = os.path.join(a.out, "mouth_yawn_testvec.h")
    with open(hdr, "w") as f:
        f.write("// Generated by train_yawn.py: 4 public test crops (2 no yawn, 2 yawn) and the int8 model logit.\n")
        f.write("#pragma once\n#include <stdint.h>\n#define YAWN_TV_N %d\n#define YAWN_TV_SIZE %d\n" % (len(pick), NET))
        f.write("static const int8_t YAWN_TV_LABEL[YAWN_TV_N] = {%s};\n" % ",".join(str(int(pub["y"][i])) for i in pick))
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
