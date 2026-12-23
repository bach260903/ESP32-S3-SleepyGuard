"""Feature 009: does connecting the page tools/xem_truc_tiep.html to the board restart it?

Chrome and Edge open a serial port with DTR and RTS on (as pyserial does by default) and send no reset. This script does
the same with the running board: connects, asks for LIVE numbers and the list of trips like the page, disconnects,
connects again. A restart shows in the time since the start (at_ms, or the "I (ms)" of the log lines) jumping back.
Numbers only. Runs in tools/board_run.ps1 as a scenario: "30 <log> tools/page_port_check.py".

Usage: python tools/page_port_check.py --port COM4 --output build/board-run/page.log"""

import argparse
import re
import sys
import time
from datetime import datetime, timezone
from pathlib import Path

STAMP = re.compile(r"[IWE] \((\d+)\) ")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port", required=True)
    ap.add_argument("--output", required=True, type=Path)
    ap.add_argument("--seconds", type=float, default=30, help="not used, the board runner gives it")
    ap.add_argument("--connections", type=int, default=3)
    a = ap.parse_args()
    import serial

    out = a.output.open("w", encoding="utf-8", newline="\n")

    def note(text):
        out.write(f"{datetime.now(timezone.utc).isoformat(timespec='milliseconds')} | {text}\n")
        out.flush()

    last, restarts, ok = None, 0, True
    for n in range(1, a.connections + 1):
        port = None
        for _ in range(40):  # after flashing the USB port comes back a little later
            try:
                port = serial.Serial(a.port, 115200, timeout=0.05, write_timeout=1.0)  # DTR and RTS on, like Chrome
                break
            except (OSError, serial.SerialException):
                time.sleep(0.25)
        if port is None:
            print(f"cannot open {a.port}")
            return 1
        note(f"PAGE_CHECK connection={n} opened")
        began, buf, lines, sent = time.monotonic(), b"", [], 0
        while time.monotonic() - began < 6:
            t = time.monotonic() - began
            if sent == 0 and t > 1.0:
                port.write(b"LIVE ON\n")
                sent = 1
            elif sent == 1 and t > 1.5:
                port.write(b"TRIP LIST\n")
                sent = 2
            buf += port.read(4096)
            *full, buf = buf.split(b"\n")
            for raw in full:
                text = raw.decode("utf-8", "replace").rstrip()
                lines.append(text)
                note(text)
        port.close()
        note(f"PAGE_CHECK connection={n} closed")
        restarted = any("ESP-ROM:" in s or "rst:0x" in s for s in lines)
        for s in lines:
            m = STAMP.search(s)
            if m:
                if last is not None and int(m[1]) + 500 < last:
                    restarted = True
                last = int(m[1])
        live = sum("LIVE " in s for s in lines)
        trips = sum("TRIP_ITEM" in s for s in lines)
        end = any("TRIP_LIST_END" in s for s in lines)
        if n > 1 and restarted:
            restarts += 1
        ok = ok and live > 5 and end
        print(f"connection {n}: {len(lines)} lines, {live} LIVE lines, {trips} trips, list complete: {end}, "
              f"restart seen: {restarted}{' (expected: just flashed)' if n == 1 and restarted else ''}")
        note(f"PAGE_CHECK connection={n} live={live} trips={trips} list_end={end} restart={restarted}")
        time.sleep(2)
    result = "PASS" if ok and restarts == 0 else ("ANSWERS_BUT_RESTARTS" if ok else "FAIL")
    print("PAGE_PORT_CHECK", result)
    note(f"PAGE_PORT_CHECK {result}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
