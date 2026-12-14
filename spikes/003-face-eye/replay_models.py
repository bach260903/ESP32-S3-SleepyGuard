"""Replay the free run of a spike log through the real eye_logic.c state machine, for the primary
model (pc=) and the shadow model (sh=), at several thresholds. Numbers only.
Usage: python replay_models.py <spike.log> [path/to/eye_logic.c]
Needs a C compiler (gcc) to build eye_logic.c as a shared library."""
import ctypes, os, re, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))


class Params(ctypes.Structure):
    _fields_ = [("suspect_ms", ctypes.c_uint32), ("alarm_ms", ctypes.c_uint32), ("reopen_ms", ctypes.c_uint32),
                ("face_grace_ms", ctypes.c_uint32), ("no_face_ms", ctypes.c_uint32),
                ("perclos_warn", ctypes.c_float), ("perclos_min_ms", ctypes.c_uint32)]


def build(src):
    out = os.path.join(tempfile.gettempdir(), "eye_logic_replay.so")
    subprocess.check_call(["gcc", "-O2", "-shared", "-fPIC", "-I", os.path.dirname(src), src, "-o", out, "-lm"])
    return ctypes.CDLL(out)


def main(log, src):
    lib = build(src)
    hdr = open(os.path.join(os.path.dirname(src), "eye_logic.h")).read()
    # sizes from the header would need a C parser: allocate generously instead
    model = ctypes.create_string_buffer(256)
    state = ctypes.create_string_buffer(8192)
    run = []
    for l in open(log, encoding="utf-8", errors="replace"):
        if "SPIKE_RUN " in l:
            run.append(dict(re.findall(r"(\w+)=([^\s]+)", l.split(" | ", 1)[-1])))
    if not run:
        print("no SPIKE_RUN lines")
        return
    segs, cur = [], None
    for d in run:
        t = int(d["t"])
        if d["exp"] == "C" and cur is None:
            cur = t
        elif d["exp"] != "C" and cur is not None:
            segs.append((cur, t))
            cur = None
    lib.drowsy_update.restype = ctypes.c_int
    names = {0: "AWAKE", 1: "SUSPECT", 2: "ALARM", 3: "NO_FACE", 4: "WARN"}
    p = Params(500, 1500, 300, 500, 2000, 0.0, 30000)
    keys = [("pc", "primary")] + ([("sh", "shadow")] if "sh" in run[0] and float(run[0]["sh"]) >= 0 else [])
    print("closures:", ", ".join("%.1f-%.1fs" % (a / 1000, b / 1000) for a, b in segs))
    for key, label in keys:
        for thr in (0.5, 0.6, 0.7, 0.8, 0.9):
            # eye_model_t: int ok; int feat; float thr; float hyst; int closed_below; (+ padding)
            ctypes.memset(model, 0, 256)
            struct = (ctypes.c_int * 2).from_buffer(model)
            struct[0], struct[1] = 1, 6
            (ctypes.c_float * 2).from_buffer(model, 8)[:] = [thr, 0.10]
            (ctypes.c_int * 1).from_buffer(model, 16)[0] = 0
            lib.drowsy_init(state, ctypes.byref(p), model)
            t0 = None
            alarm_t = []
            for d in run:
                t = int(d["t"])
                ok = d["ok"] == "1"
                v = float(d[key]) if ok else 0.0
                s = lib.drowsy_update(state, ctypes.c_uint32(t + 100000), ctypes.c_int(ok), ctypes.c_float(v))
                if names.get(s) == "ALARM":
                    alarm_t.append((t, d["exp"]))
            hit = []
            for a, b in segs:
                first = [t for t, _ in alarm_t if a <= t <= b + 1000]
                hit.append("%.1fs" % ((first[0] - a) / 1000) if first else "miss")
            false = [t for t, e in alarm_t if not any(a <= t <= b + 1000 for a, b in segs)]
            print("  %-7s thr=%.1f closures: %s  false-alarm frames: %d" % (label, thr, " ".join(hit), len(false)))


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else os.path.join(HERE, "firmware", "main", "eye_logic.c"))
