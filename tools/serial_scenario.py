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

Feature 008 (CONFIG_BRINGUP_DETECT_INJECT): "<t> INJECT <file>" sends the public test pictures of a
tools/make_inject_set.py file, one at a time (the next one after the board's INJ_RESULT line), then ends the run.

Usage: python serial_scenario.py --port COM4 --scenario tools/scenarios/us1.txt --seconds 70 --output x.log
"""

import argparse
import struct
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

            def pump() -> list:
                """reads what has arrived, logs the complete lines and returns them"""
                pending.extend(port.read(max(1, port.in_waiting)))
                lines = []
                while (i := pending.find(b"\n")) >= 0:
                    text = pending[:i].decode("utf-8", errors="replace").rstrip()
                    del pending[: i + 1]
                    emit(text)
                    lines.append(text)
                return lines

            def inject(path: str) -> None:
                sent = repeated = 0
                with open(path, "rb") as f:
                    if f.read(8) != b"INJSET1\n":
                        emit("SCENARIO_INJECT_DONE sent=0 (not an inject set)")
                        return
                    count, width, height = struct.unpack("<III", f.read(12))
                    size = width * height * 2
                    began = time.monotonic()
                    for _ in range(count):
                        head, pixels = f.read(12), f.read(size)
                        if len(pixels) < size or time.monotonic() >= end:
                            break
                        mark = "INJ_RESULT id=%d " % struct.unpack("<I", head[:4])[0]
                        answer = False
                        for _attempt in range(3):
                            try:
                                port.write(b"INJ1" + head)
                                for i in range(0, size, 4096):
                                    port.write(pixels[i : i + 4096])
                            except serial.SerialTimeoutException:
                                emit("SCENARIO_INJECT write timeout")
                            until = time.monotonic() + 8.0
                            bad = False
                            while not answer and not bad and time.monotonic() < until:
                                for text in pump():
                                    answer = answer or mark in text
                                    bad = bad or "INJ_BAD" in text
                            if answer:
                                break
                            repeated += 1
                        sent += answer
                        if sent % 100 == 0:
                            print(f"{sent}/{count} pictures, {(time.monotonic() - began) / max(1, sent):.2f} s each", flush=True)
                emit(f"SCENARIO_INJECT_DONE sent={sent}/{count} repeated={repeated} seconds={time.monotonic() - began:.0f}")
            while time.monotonic() < end:
                if time.monotonic() < pause_until:
                    time.sleep(0.01)
                else:
                    if pause_until:
                        emit("SCENARIO_RESUME_READ")
                        pause_until = 0.0
                    for text in pump():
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
                    if cmd.startswith("INJECT "):
                        inject(cmd.split(" ", 1)[1].strip())
                        if idx == len(steps):
                            end = min(end, time.monotonic() + 1.0)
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
