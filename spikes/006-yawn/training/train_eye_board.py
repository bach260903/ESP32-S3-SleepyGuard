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


def load_board(folder):
    runs = {}
    for f in sorted(glob.glob(os.path.join(folder, "*.npz"))):
        z = np.load(f, allow_pickle=False)
        if len(z["eye_x"]) == 0 or "eye_step" not in z.files:
            continue
        steps = z["steps"].tolist()
        skip = np.array([any(s in steps[i].lower() for s in SKIP) if i >= 0 else True for i in z["eye_step"]])
        runs[os.path.splitext(os.path.basename(f))[0]] = {
            "x": z["eye_x"], "y": z["eye_y"].astype(np.int64), "t": z["eye_t"], "part": z["eye_part"],
            "step": z["eye_step"], "steps": steps, "skip": skip, "p_board": z["eye_p"]}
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
    mo, mc = float(np.median(P[S == cal[0]])), float(np.median(P[S == cal[1]]))
    thr = min(0.8, max(0.2, (mo + mc) / 2))
    use = ~K & (S != cal[0]) & (S != cal[1])
    op, cl = P[use & (Y == 0)], P[use & (Y == 1)]
    per_step = {run["steps"][s]: [int(Y[S == s][0]), round(float(np.median(P[S == s])), 3),
                                  round(float(np.mean(P[S == s] >= thr)), 3)] for s in sorted(set(S.tolist()))}
    return {"thr": round(thr, 3), "cal_open": round(mo, 3), "cal_closed": round(mc, 3),
            "open_read_closed": round(float(np.mean(op >= thr)), 4), "closed_read_open": round(float(np.mean(cl < thr)), 4),
            "balanced": round(1 - (float(np.mean(op >= thr)) + float(np.mean(cl < thr))) / 2, 4),
            "auc": round(auc(P[use], Y[use]), 4), "frames": int(use.sum()), "steps": per_step}


def short(r):
    return {k: r[k] for k in ("thr", "balanced", "auc", "open_read_closed", "closed_read_open")}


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
    a = ap.parse_args()
    sys.path.insert(0, a.train_eye)
    import train_eye  # build_model, augment (old)
    import torch
    os.makedirs(a.out, exist_ok=True)
    torch.set_num_threads(max(1, os.cpu_count() or 1))
    pub = load_public(a.data_dir)
    runs = load_board(a.board)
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

    lossf = torch.nn.BCEWithLogitsLoss()

    def fit(model, epochs, steps, lr, make, val, tag):
        opt = torch.optim.AdamW(model.parameters(), lr=lr, weight_decay=1e-4)
        sched = torch.optim.lr_scheduler.OneCycleLR(opt, max_lr=lr, total_steps=epochs * steps)
        best, state = -1.0, None
        for ep in range(epochs):
            model.train()
            t0, tot = time.time(), 0.0
            for _ in range(steps):
                x, y = make()
                loss = lossf(model(x).squeeze(1), y * 0.95 + 0.025)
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
        for k, v in runs.items():
            r[k] = score_run(v, predict(model, v["x"]))
            log("public/%s on %s: %s" % (aug, k, short(r[k])))
        log("public/%s public test: %s" % (aug, r["public_test"]))
        report["public_only"][aug] = r

    # ---------------- fine tuning: half public, half board crops (as many open as closed)
    def tune(aug, names, tag):
        torch.manual_seed(1)
        random.seed(1)
        model = train_eye.build_model("v2")
        model.load_state_dict(torch.load(os.path.join(a.out, "public_%s.pt" % aug)))
        pools = []
        for lab in (0, 1):
            x = np.concatenate([runs[k]["x"][(runs[k]["y"] == lab) & ~runs[k]["skip"]] for k in names])
            pools.append(torch.from_numpy(x))

        def make():
            xp, yp = batch(["mrl", "hf"], a.batch // 2, "g" if aug == "g" else "old")
            q = a.batch // 4
            xb = torch.cat([p[torch.randint(0, len(p), (q,))] for p in pools]).float().div_(255).unsqueeze(1)
            # real glasses are in the picture already: draw others only now and then, gentler geometry
            xb = augment_g(xb, p_glasses=0.15, strength=0.6)
            return torch.cat([xp, xb]), torch.cat([yp, torch.zeros(q), torch.ones(q)])

        # the last epochs of the falling learning rate are taken: no board picture is used for choosing
        return fit(model, a.ft_epochs, a.ft_steps, 6e-4, make, lambda m: (0.0, ""), tag)

    preds = {}
    for aug in a.augs.split(","):
        report["left_out"][aug] = {}
        for held in runs:
            others = [k for k in runs if k != held]
            model = tune(aug, others, "tune/%s without %s" % (aug, held))
            p = predict(model, runs[held]["x"])
            preds["%s|%s" % (aug, held)] = p
            r = score_run(runs[held], p)
            r["public_test"] = public_eval(model, 2)
            report["left_out"][aug][held] = r
            log("tuned/%s, unseen run %s: %s public %s" % (aug, held, short(r), r["public_test"]))
    np.savez_compressed(os.path.join(a.out, "cv_pred.npz"), **{k.replace("|", "__"): v for k, v in preds.items()})
    mean = {aug: float(np.mean([r["balanced"] for r in rr.values()])) for aug, rr in report["left_out"].items()}
    pick = max(mean, key=mean.get)
    report["picked"] = pick
    log("mean balanced accuracy on unseen runs:", {k: round(v, 4) for k, v in mean.items()}, "-> final from", pick)

    # ---------------- final model: every board run
    model = tune(pick, list(runs), "final/" + pick)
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


if __name__ == "__main__":
    main()
