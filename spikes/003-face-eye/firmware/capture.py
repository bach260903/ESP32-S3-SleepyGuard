"""Capture text lines from the board until a marker appears. Text only, no image data.
SPIKE_SAY lines are shown big in this window and beep N times so the person in front
of the camera can follow the cues with eyes closed."""
import argparse, time, sys
from datetime import datetime, timezone
import serial

try:
    import winsound
except ImportError:  # not on Windows
    winsound = None

def beep(n):
    for _ in range(n):
        if winsound:
            winsound.Beep(1200, 180)
        else:
            sys.stdout.write("\a")
        time.sleep(0.12)

ap = argparse.ArgumentParser()
ap.add_argument("--port", required=True)
ap.add_argument("--seconds", type=float, default=400)
ap.add_argument("--until", default="SPIKE_DONE")
ap.add_argument("--output", required=True)
a = ap.parse_args()
p = serial.Serial(port=None, baudrate=115200, timeout=0.05)
p.dtr = False
p.rts = False
p.port = a.port
with p, open(a.output, "w", encoding="utf-8") as log:
    p.rts = True
    p.dtr = False
    time.sleep(0.2)
    p.rts = False
    p.dtr = False
    time.sleep(0.2)
    p.dtr = True
    start = time.monotonic()
    pend = bytearray()
    done = False
    while time.monotonic() - start < a.seconds and not done:
        pend.extend(p.read(max(1, p.in_waiting)))
        while b"\n" in pend:
            raw, _, pend = pend.partition(b"\n")
            line = raw.decode("utf-8", errors="replace").rstrip()
            stamp = datetime.now(timezone.utc).isoformat(timespec="milliseconds")
            log.write(f"{stamp} | {line}\n")
            log.flush()
            if line.startswith("SPIKE_SAY "):
                parts = line.split(" ", 2)
                n = int(parts[1]) if len(parts) > 1 and parts[1].isdigit() else 0
                text = parts[2] if len(parts) > 2 else ""
                print("\n>>>>>>>>  " + text + "  <<<<<<<<\n", flush=True)
                beep(n)
            elif line.startswith(("SPIKE_CAM ", "SPIKE_BEST", "SPIKE_CALIB", "SPIKE_STATE", "SPIKE_ERROR", "SPIKE_AIM", "SPIKE_CAMSUM")):
                print(line, flush=True)
            if a.until in line:
                done = True
    print("captured", "complete" if done else "timeout")
