"""Feature 010: reads the trips that the board has recorded and sums them up. The board is not restarted: it goes on
watching and recording meanwhile. Numbers only, there are no pictures in the recorder.

The lines of the board go into the log as they come (TRIP_ITEM, TRIP_DATA, ...), so a log can be summed up again later.
For every trip with somebody in the seat: how long the eyes were watched, pictures a second, the calibration, every alarm
with what was read before it, alarms an hour, yawns, and how the readings of the open eyes lie against the threshold.

Runs in tools/board_run.ps1 as a scenario ("600 <log> tools/read_trips.py ="), or by itself:
  python tools/read_trips.py --port COM4 --output build/board-run/trips.log
  python tools/read_trips.py --log build/board-run/trips.log
Double-click for the user: tools/doc_chuyen_di.bat. Output without accents: it goes to a Windows console."""

import argparse
import base64
import re
import statistics
import sys
import time
from datetime import datetime, timezone
from pathlib import Path

PHASE = ["AWAKE", "SUSPECT", "ALARM", "CAMERA_FAULT", "NO_FACE", "FACE_LOST_ALARM"]
EV_STATE, EV_CALIB, EV_CALIB_FAIL, EV_YAWN, EV_ADVICE, EV_POSTURE, EV_BUTTON = range(1, 8)
MIN_WATCHED = 30  # seconds; shorter starts are flashing and trying out, as in tools/xem_truc_tiep.html


def check_byte(p):
    c = 0x5A
    for b in p:
        c ^= b
        for _ in range(8):
            c = ((c << 1) ^ 7) & 255 if c & 0x80 else (c << 1) & 255
    return 0xFE if c == 255 else c


def decode(r):
    """16 bytes -> ("second", {...}), ("event", {...}), ("boot", {...}) or None (components/trip_log)"""
    if len(r) != 16 or not 1 <= r[0] <= 3 or check_byte(r[:15]) != r[15]:
        return None
    u16 = lambda i: r[i] | r[i + 1] << 8
    none = lambda v: None if v == 255 else v
    t = r[1] | r[2] << 8 | r[3] << 16
    if r[0] == 1:
        return "boot", {"start": int.from_bytes(r[1:5], "little"), "reason": r[5]}
    if r[0] == 3:
        return "event", {"t": t + u16(13) / 1000, "code": r[4], "a": u16(5), "b": u16(7), "c": u16(9), "d": u16(11)}
    return "second", {"t": t, "phase": r[4] & 7, "watching": r[4] >> 3 & 1, "level": r[4] >> 4 & 3, "face": r[5],
                      "closed": none(r[6]), "p": none(r[7]), "yawn": none(r[8]), "d": r[9], "x": 2 * r[10], "y": r[11],
                      "away": none(r[12]), "pictures": r[13], "yaw": r[14] - 256 if r[14] > 127 else r[14]}


def parse(lines):
    """the dumps of a log: {start: {"seconds": [...], "events": [...], "missing": lines lost, "bad": broken records}}"""
    items, trips, cur = [], {}, None
    for l in lines:
        if m := re.search(r"TRIP_ITEM (start=.*)", l):
            items.append({k: int(v) for k, v in re.findall(r"(\w+)=(\d+)", m[1])})
        elif m := re.search(r"TRIP_DATA i=(\d+) (\S+)", l):
            if cur is None or int(m[1]) == 0:
                cur = {"seconds": [], "events": [], "missing": 0, "bad": 0, "next": 0}
            cur["missing"] += abs(int(m[1]) - cur["next"])
            cur["next"] = int(m[1]) + 1
            try:
                b = base64.b64decode(m[2], validate=True)
            except ValueError:
                cur["bad"] += 1
                continue
            for i in range(0, len(b), 16):
                r = b[i : i + 16]
                if len(r) == 16 and r[0] == 0:
                    continue  # the last line is filled up
                got = decode(r)
                if got is None:
                    cur["bad"] += 1
                elif got[0] != "boot":
                    cur[got[0] + "s"].append(got[1])
        elif (m := re.search(r"TRIP_DUMP_END start=(\d+) records=(\d+) lines=(\d+)", l)) and cur is not None:
            cur["missing"] += abs(int(m[3]) - cur["next"])
            trips[int(m[1])] = cur
            cur = None
    return items, trips


def clock(s):
    s = int(s)
    return "%d:%02d:%02d" % (s // 3600, s // 60 % 60, s % 60) if s >= 3600 else "%d:%02d" % (s // 60, s % 60)


def med(v):
    return statistics.median(v) if v else 0.0


def alarms_of(events, end):
    """(from, to) of every ALARM"""
    out, since = [], None
    for e in events:
        if e["code"] != EV_STATE:
            continue
        if since is not None and e["a"] == 2:
            out.append((since, e["t"]))
            since = None
        if e["b"] == 2:
            since = e["t"]
    if since is not None:
        out.append((since, end))
    return out


def report(start, trip, say):
    sec, ev = trip["seconds"], sorted(trip["events"], key=lambda e: e["t"])
    if not sec:
        say("Lan bat may %d: khong co giay nao." % start)
        return
    seen = [s for s in sec if s["face"] > 0]
    watched = [s for s in seen if s["watching"]]
    end = sec[-1]["t"] + 1
    say("")
    say("=== Lan bat may %d: dai %s, thay mat %s, canh mat %s" % (start, clock(end - sec[0]["t"]), clock(len(seen)), clock(len(watched))))
    if trip["missing"] or trip["bad"]:
        say("  THIEU %d dong, %d ban ghi hong: doc lai." % (trip["missing"], trip["bad"]))
    full = [s["pictures"] for s in watched if s["face"] == 100]
    if full:
        say("  Toc do khi thay mat: %d khung moi giay (thap nhat 10 %%: %d)" % (med(full), sorted(full)[len(full) // 10]))
    thr, moved = None, []
    for e in ev:
        if e["code"] == EV_CALIB:
            thr = e["a"] / 1000
            if e["d"] == 4:  # D-034: follows the driver; summed up below
                moved.append((e["t"], thr, e["b"] / 1000))
                continue
            how = {0: "hieu chinh", 1: "hieu chinh hong, muc mac dinh", 2: "hieu chinh hong, tu mat mo", 3: "tu bat dau canh"}.get(e["d"], "?")
            say("  %s %s: mo %.2f, nham %.2f, nguong %.2f" % (clock(e["t"]), how, e["b"] / 1000, e["c"] / 1000, thr))
        elif e["code"] == EV_CALIB_FAIL:
            say("  %s hieu chinh hong lan %d: mo %.2f, nham %.2f" % (clock(e["t"]), e["a"], e["b"] / 1000, e["c"] / 1000))
        elif e["code"] == EV_BUTTON:
            say("  %s nut BOOT: %s" % (clock(e["t"]), "bam" if e["a"] == 1 else "giu 2 giay"))
    if moved:
        say("  Nguong doi theo mat mo %d lan, tu %.2f den %.2f: %s" % (len(moved), min(m[1] for m in moved), max(m[1] for m in moved),
            ", ".join("%s %.2f" % (clock(m[0]), m[1]) for m in moved[:10])))
    if watched:
        ps = [s["p"] for s in watched if s["p"] is not None and s["closed"] is not None]
        opened = [s["p"] for s in watched if s["closed"] == 0 and s["p"] is not None]
        away = [s for s in watched if (s["away"] or 0) >= 50]
        say("  Mat nham %.1f %% thoi gian canh; roi tu the lai %.0f %%" %
            (sum(s["closed"] or 0 for s in watched) / len(watched), 100 * len(away) / len(watched)))
        if opened and thr:
            near = [p for p in opened if p >= 100 * thr - 10]
            say("  So doc khi mat mo: giua %.0f, 95 %% duoi %.0f, nguong %.0f; sat nguong hoac hon: %.1f %% so giay" %
                (med(opened), sorted(opened)[min(len(opened) - 1, len(opened) * 95 // 100)], 100 * thr, 100 * len(near) / len(ps)))
    at = {s["t"]: s for s in sec}
    al = alarms_of(ev, end)
    hours = len(watched) / 3600
    say("  BAO DONG: %d lan%s" % (len(al), ", %.1f lan moi gio" % (len(al) / hours) if hours >= 0.15 else ""))
    base = [s for s in watched if s["closed"] == 0]
    for a, b in al:
        w = [at[t] for t in range(int(a) - 3, int(b) + 1) if t in at and at[t]["face"] > 0]
        line = "    %s, keu %.1f giay" % (clock(a), b - a)
        if w and base:
            line += "; so doc %s; roi tu the %.0f %%; quay dau %+.2f, mat lech %+.1f khoang mat ngang, %+.1f doc" % (
                " ".join("%s" % ("-" if s["p"] is None else s["p"]) for s in w[:8]), sum(s["away"] or 0 for s in w) / len(w),
                (med([s["yaw"] for s in w]) - med([s["yaw"] for s in base])) / 100,
                (med([s["x"] for s in w]) - med([s["x"] for s in base])) / max(1, med([s["d"] for s in base])),
                (med([s["y"] for s in w]) - med([s["y"] for s in base])) / max(1, med([s["d"] for s in base])))
        say(line)
    count = lambda code, ok=lambda e: True: [e for e in ev if e["code"] == code and ok(e)]
    lost = count(EV_STATE, lambda e: e["b"] == 5)
    yawns, adv = count(EV_YAWN), count(EV_ADVICE)
    say("  Nham 0,75 giay roi mo lai: %d; mat mat luc dang nham: %d; khong thay mat: %d lan" %
        (len(count(EV_STATE, lambda e: e["b"] == 1)) - len(al), len(lost), len(count(EV_STATE, lambda e: e["b"] == 4))))
    say("  NGAP: %d%s" % (len(yawns), ": " + ", ".join("%s (%.1f s)" % (clock(e["t"]), e["a"] / 1000) for e in yawns[:12]) if yawns else ""))
    say("  KHUYEN NGHI: %d%s" % (len(adv), ": " + ", ".join("%s muc %d" % (clock(e["t"]), e["a"]) for e in adv[:12]) if adv else ""))
    say("  Nho them tu the lai: %d" % len(count(EV_POSTURE)))


def summary(lines, say):
    items, trips = parse(lines)
    for n in sorted(trips):
        report(n, trips[n], say)
    if not trips:
        say("Chua co chuyen nao co nguoi ngoi lai (%d lan bat may)." % len(items))
    return trips


def read_board(a, say):
    import serial

    port = None
    for _ in range(40):
        try:
            port = serial.Serial(a.port, 115200, timeout=0.05, write_timeout=1.0)
            break
        except (OSError, serial.SerialException) as e:
            why = e
            time.sleep(0.25)
    if port is None:
        say("Khong mo duoc cong %s: %s. Dong trang xem truc tiep va cua so khac dang dung board." % (a.port, why))
        return None
    # RTS first, then DTR, and RTS again (Windows sends DTR only together with RTS): otherwise the board restarts when
    # the port is closed. Same sequence as tools/xem_truc_tiep.html, checked with tools/page_port_check.py
    try:
        port.rts = False
        port.dtr = False
        port.rts = False
    except OSError:
        pass  # a test without real lines
    a.output.parent.mkdir(parents=True, exist_ok=True)
    lines, buf, end = [], b"", time.monotonic() + a.seconds
    with port, a.output.open("w", encoding="utf-8", newline="\n") as out:

        def wait_for(mark, seconds):
            nonlocal buf
            until = min(end, time.monotonic() + seconds)
            while time.monotonic() < until:
                got = port.read(4096)
                if got:
                    until = max(until, min(end, time.monotonic() + seconds))  # as long as lines keep coming
                buf += got
                *full, buf = buf.split(b"\n")
                found = False
                for raw in full:
                    text = raw.decode("utf-8", "replace").rstrip()
                    lines.append(text)
                    out.write("%s | %s\n" % (datetime.now(timezone.utc).isoformat(timespec="milliseconds"), text))
                    found = found or mark in text
                if found:
                    return True
            return False

        def ask(cmd, mark, seconds):
            for _ in range(3):
                port.write((cmd + "\n").encode("ascii"))
                if wait_for(mark, seconds):
                    return True
            return False

        if not ask("TRIP LIST", "TRIP_LIST_END", 15):
            say("Board khong tra loi TRIP LIST. Rut cap, cam lai, doi 5 giay roi thu lai.")
            return None
        items, _ = parse(lines)
        want = [i for i in items if i["watched"] >= MIN_WATCHED or a.all]
        if a.start:
            want = [i for i in items if i["start"] in a.start]
        say("Board co %d lan bat may, doc %d lan co nguoi ngoi: %s" % (len(items), len(want), " ".join(str(i["start"]) for i in want) or "-"))
        for i in want:
            if not ask("TRIP DUMP %d" % i["start"], "TRIP_DUMP_END start=%d " % i["start"], 15):
                say("Lan bat may %d: doc chua het." % i["start"])
    return lines


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--port")
    ap.add_argument("--output", type=Path, help="log to write")
    ap.add_argument("--seconds", type=float, default=600, help="stop after this long")
    ap.add_argument("--start", type=int, nargs="*", help="only these starts of the board")
    ap.add_argument("--all", action="store_true", help="also starts with nobody in the seat")
    ap.add_argument("--log", type=Path, help="sum up this log, no board needed")
    a = ap.parse_args()
    text = []

    def say(s):
        print(s, flush=True)
        text.append(s)

    if a.log:
        lines = a.log.read_text(encoding="utf-8", errors="replace").splitlines()
    elif a.port and a.output:
        lines = read_board(a, say)
        if lines is None:
            return 1
    else:
        ap.error("--port and --output, or --log")
    summary(lines, say)
    if a.output:
        a.output.with_name(a.output.stem + "-result.txt").write_text("\n".join(text) + "\n", encoding="utf-8")
    return 0


if __name__ == "__main__":
    sys.exit(main())
