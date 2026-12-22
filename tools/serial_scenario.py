"""Feature 002 bench: reset the board, capture the console, and send timed mock commands.

Scenario file: one command per line as "<seconds after ALERT_READY> <command text>", '#' comments.
Directives: "<t> PAUSE_READ <seconds>" stops reading the port (the board's console output backs up, as
when nobody reads the serial port); "<t> BURST <n> <command>" sends a command n times back to back.
Every sent command is written into the log as "SCENARIO_SENT t=<s> cmd=<text>" so the log alone shows
what the board received. Text only: no image data (contracts/serial.md).

Feature 004 (a person in front of the camera): "<t> SAY <label> <text>" sends nothing to the board; it
prints the instruction in this window, plays a PC beep (label C: two short high beeps = close the eyes,
O: one long low beep = open them; other labels silent) and logs "SCENARIO_CUE t=<s> label=<label>
text=<text>" for tools/check_detect_log.py. Labels: O open, C closed, S short closure, D looking down
with the eyes open, N face out of the frame, - information only.
Labelled eval builds: the board's EVAL_CUE step texts are printed in this window as they come.

Usage: python serial_scenario.py --port COM4 --scenario tools/scenarios/us1.txt --seconds 70 --output x.log
"""

import argparse
import sys

try:
    import winsound  # Windows only: cue beeps for the person in front of the camera
except ImportError:  # pragma: no cover
    winsound = None


def cue_beep(label: str) -> None:
    if winsound is None:
        return
    try:
        if label == "C":
            winsound.Beep(1200, 120)
            winsound.Beep(1200, 120)
        elif label == "O":
            winsound.Beep(600, 450)
    except RuntimeError:
        pass
import time
from datetime import datetime, timezone
from pathlib import Path


def load(path: Path):
    steps = []
    for raw in path.read_text(encoding="utf-8").splitlines():
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        at, _, cmd = line.partition(" ")
        steps.append((float(at), cmd.strip()))
    return sorted(steps, key=lambda s: s[0])


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--port", required=True)
    ap.add_argument("--scenario", required=True, type=Path)
    ap.add_argument("--seconds", required=True, type=float)
    ap.add_argument("--output", required=True, type=Path)
    ap.add_argument("--ready", default="ALERT_READY|EVAL_START", help="markers ('|' between) that start the clock")
    ap.add_argument("--ready-timeout", type=float, default=20.0)
    a = ap.parse_args()
    import serial

    steps = load(a.scenario)
    a.output.parent.mkdir(parents=True, exist_ok=True)
    # the USB port re-enumerates after flashing: retry opening for a while
    port = None
    last_error = None
    for _ in range(30):
        try:
            port = serial.Serial(port=None, baudrate=115200, timeout=0.02, write_timeout=1.0)
            port.dtr = False
            port.rts = False
            port.port = a.port
            port.open()
            break
        except (OSError, serial.SerialException) as error:
            last_error = error
            port = None
            time.sleep(0.5)
    if port is None:
        print(f"scenario failed: cannot open {a.port}: {last_error}", file=sys.stderr)
        return 1
    try:
        with port, a.output.open("w", encoding="utf-8", newline="\n") as out:
            # reset into the app (native USB Serial/JTAG), same sequence as capture_serial.py --usb-jtag
            port.dtr = False
            port.rts = True
            port.dtr = port.dtr
            time.sleep(0.2)
            port.rts = False
            port.dtr = port.dtr
            time.sleep(0.2)
            port.dtr = True
            port.rts = False
            out.write(f"# scenario port={a.port} file={a.scenario.as_posix()} seconds={a.seconds} "
                      f"started_utc={datetime.now(timezone.utc).isoformat(timespec='seconds')}\n")

            def emit(text: str) -> None:
                ts = datetime.now(timezone.utc).isoformat(timespec="milliseconds")
                out.write(f"{ts} | {text}\n")
                out.flush()

            start = time.monotonic()
            end = start + a.seconds
            t0 = None
            idx = 0
            pending = bytearray()
            pause_until = 0.0
            while time.monotonic() < end:
                if time.monotonic() < pause_until:
                    time.sleep(0.01)
                else:
                    if pause_until:
                        emit("SCENARIO_RESUME_READ")
                        pause_until = 0.0
                    pending.extend(port.read(max(1, port.in_waiting)))
                while b"\n" in pending:
                    line, _, rest = pending.partition(b"\n")
                    pending = bytearray(rest)
                    text = line.decode("utf-8", errors="replace").rstrip()
                    emit(text)
                    if "EVAL_CUE " in text and 'text="' in text:
                        # labelled runs: show the board's own step text to the person in front of the camera
                        step = text.split('text="', 1)[1].rstrip('"')
                        print("\n>>> " + step + "\n", flush=True)
                    if t0 is None and any(m in text for m in a.ready.split("|")):
                        t0 = time.monotonic()
                        emit(f"SCENARIO_START steps={len(steps)}")
                if t0 is None and time.monotonic() - start > a.ready_timeout:
                    t0 = time.monotonic()
                    emit("SCENARIO_START steps=%d (ready marker not seen)" % len(steps))
                while t0 is not None and idx < len(steps) and time.monotonic() - t0 >= steps[idx][0]:
                    at, cmd = steps[idx]
                    idx += 1
                    if cmd.startswith("SAY "):
                        _, label, text = (cmd + " ").split(" ", 2)
                        text = text.strip()
                        emit(f"SCENARIO_CUE t={at:.2f} label={label} text={text}")
                        print(f"\n>>> [{at:5.1f} s] {text}\n", flush=True)
                        cue_beep(label)
                        continue
                    if cmd.startswith("PAUSE_READ "):
                        pause_until = time.monotonic() + float(cmd.split()[1])
                        emit(f"SCENARIO_PAUSE_READ t={at:.2f} seconds={cmd.split()[1]}")
                        continue
                    repeat = 1
                    if cmd.startswith("BURST "):
                        _, n, cmd = cmd.split(" ", 2)
                        repeat = int(n)
                    for _ in range(repeat):
                        try:
                            port.write((cmd + "\n").encode("ascii"))
                            port.flush()
                            emit(f"SCENARIO_SENT t={at:.2f} cmd={cmd}")
                        except serial.SerialTimeoutException:
                            emit(f"SCENARIO_SEND_TIMEOUT t={at:.2f} cmd={cmd} (board is not reading input)")
            if pending:
                emit(pending.decode("utf-8", errors="replace").rstrip())
            emit(f"SCENARIO_END steps={idx}/{len(steps)}")
    except (OSError, serial.SerialException) as error:
        print(f"scenario failed: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
