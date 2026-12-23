"""Feature 009: writes the live numbers of the running board into a log, about ten lines a second: p(closed) of each eye,
threshold, posture, state. Numbers only, no pictures. The board is not restarted and goes on watching.

Runs in tools/board_run.ps1 as a scenario ("600 <log> tools/live_log.py ="), or by itself:
  python tools/live_log.py --port COM4 --seconds 600 --output build/board-run/live.log"""

import argparse
import sys
import time
from datetime import datetime, timezone
from pathlib import Path


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", required=True)
    ap.add_argument("--output", required=True, type=Path)
    ap.add_argument("--seconds", type=float, default=600)
    a = ap.parse_args()
    import serial

    port = None
    for _ in range(40):
        try:
            port = serial.Serial(a.port, 115200, timeout=0.05, write_timeout=1.0)
            break
        except (OSError, serial.SerialException):
            time.sleep(0.25)
    if port is None:
        print("cannot open", a.port)
        return 1
    # as in read_trips.py: otherwise the board restarts when the port is closed
    port.rts = False
    port.dtr = False
    port.rts = False
    a.output.parent.mkdir(parents=True, exist_ok=True)
    end, ask, buf, n = time.monotonic() + a.seconds, 0.0, b"", 0
    with port, a.output.open("w", encoding="utf-8", newline="\n") as out:
        while time.monotonic() < end:
            if time.monotonic() >= ask:  # the board stops by itself a minute after the last LIVE ON
                port.write(b"LIVE ON\n")
                ask = time.monotonic() + 20
            buf += port.read(4096)
            *full, buf = buf.split(b"\n")
            for raw in full:
                text = raw.decode("utf-8", "replace").rstrip()
                n += "LIVE t=" in text
                out.write("%s | %s\n" % (datetime.now(timezone.utc).isoformat(timespec="milliseconds"), text))
            out.flush()
        port.write(b"LIVE OFF\n")
    print("%d live lines" % n)
    return 0 if n else 1


if __name__ == "__main__":
    sys.exit(main())
