"""Check a feature 002 scenario log against the spec timings (SC-001..SC-004, SC-006).

Feature 004: camera observations (ALERT_OBS lines) count like accepted mock inputs, and the D-018
face-lost pattern (NO_FACE after SUSPECT/ALARM -> FACE_LOST_ALARM at 5 s, capped at 1 minute) is checked.

Reads MOCK_INPUT / ALERT_OBS / ALERT_STATE / ALERT_OUTPUT / ALERT_FAULT / FRAME_REPORT lines (all at_ms on the board
clock) and prints one line per check plus ALERT_CHECK PASS/FAIL. Text only.
Usage: python check_alert_log.py <log> [--tolerance-ms 100]
"""

import argparse
import re
import sys

KV = re.compile(r"(\w+)=([^\s]+)")


def parse(path):
    events = []
    for raw in open(path, encoding="utf-8", errors="replace"):
        for tag in ("ALERT_ALARM_TIMEOUT", "ALERT_HEALTH", "MOCK_INPUT", "ALERT_OBS", "ALERT_STATE", "ALERT_OUTPUT", "ALERT_FAULT_UPDATE", "ALERT_FAULT", "FRAME_REPORT",
                    "SCENARIO_SENT", "ALERT_READY", "ALERT_DROPPED"):
            i = raw.find(tag + " ")
            if i >= 0:
                d = dict(KV.findall(raw[i:]))
                d["tag"] = tag
                d["line"] = raw[i:].strip()
                events.append(d)
                break
    return events


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("log")
    ap.add_argument("--tolerance-ms", type=int, default=100)
    ap.add_argument("--allow-drops", action="store_true", help="dropped log lines are expected (console not read)")
    ap.add_argument("--min-frame-reports", type=int, default=0)
    ap.add_argument("--max-loop-gap-ms", type=int, default=60)
    a = ap.parse_args()
    ev = parse(a.log)
    tol = a.tolerance_ms
    ok = True

    def check(cond, text):
        nonlocal ok
        print(("PASS " if cond else "FAIL ") + text)
        ok = ok and cond

    # LIVE and TRIP commands (features 009, 010) answer with numbers, not with a MOCK_INPUT line
    sent = [e for e in ev if e["tag"] == "SCENARIO_SENT" and
            not re.search(r"cmd=(LIVE (ON|OFF)|TRIP (LIST|DUMP \d+|ERASE ALL))\s*$", e["line"])]
    mocks = [e for e in ev if e["tag"] == "MOCK_INPUT"]
    print(f"scenario commands sent={len(sent)} mock responses={len(mocks)} "
          f"accepted={sum(m.get('result') == 'accepted' for m in mocks)} "
          f"rejected={sum(m.get('result') == 'rejected' for m in mocks)}")
    if a.allow_drops:
        check(len(mocks) <= len(sent), "no extra MOCK_INPUT responses (some may be dropped with the console unread)")
    else:
        check(len(mocks) == len(sent), "every sent command got exactly one MOCK_INPUT response")
    for m in mocks:
        if m.get("result") == "rejected":
            print(f"  rejected: reason={m.get('reason')} kind={m.get('kind', '-')}")

    # replay closure starts from accepted inputs
    closure = None
    in_fault = False
    phase = "AWAKE"
    buzzer = 0
    cue_on = False  # the buzzer is playing a calibration cue or an advice, which open eyes do not stop
    muted_since = None
    suspect_d, alarm_d, off_lat, fault_on_lat = [], [], [], []
    pending_off = None
    fault_start = None
    fault_logs = []
    beeps_after_ack = 0
    for e in ev:
        tag = e["tag"]
        if tag in ("MOCK_INPUT", "ALERT_OBS") and e.get("result") == "accepted":
            at = int(e["at_ms"])
            kind = e["kind"]
            if kind == "CLOSED" and not in_fault and closure is None:
                closure = at
            elif kind == "NO_FACE" and phase in ("NO_FACE", "FACE_LOST_ALARM"):
                pass  # the same loss goes on: D-018 keeps its pattern
            elif kind in ("OPEN", "NO_FACE") and not in_fault:
                closure = None
                muted_since = None
                if buzzer and not cue_on:
                    pending_off = at
            elif kind == "ACK" and phase in ("SUSPECT", "ALARM", "CAMERA_FAULT", "FACE_LOST_ALARM"):
                muted_since = at
                if buzzer:
                    pending_off = at
            elif kind == "CAMERA_FAULT":
                closure = None
            elif kind == "CAMERA_RECOVERED":
                closure = None
                muted_since = None
        elif tag == "ALERT_STATE":
            at = int(e["at_ms"])
            phase = e["to"]
            if e["to"] == "SUSPECT" and closure is not None:
                suspect_d.append(at - closure)
            if e["to"] == "ALARM" and closure is not None:
                alarm_d.append(at - closure)
            if e["to"] == "CAMERA_FAULT":
                in_fault = True
                fault_start = at
                closure = None
                muted_since = None
            if e["from"] == "CAMERA_FAULT":
                in_fault = False
            if e["to"] in ("AWAKE", "NO_FACE") and e.get("reason") in ("eye_open", "face_lost", "camera_recovered"):
                muted_since = None
        elif tag == "ALERT_OUTPUT":
            at = int(e["at_ms"])
            new = int(e["buzzer"])
            if new == 0 and buzzer == 1 and pending_off is not None:
                off_lat.append(at - pending_off)
                pending_off = None
            if new == 1 and muted_since is not None and e.get("cue", "NONE") == "NONE":
                beeps_after_ack += 1
            if new == 1 and fault_start is not None and e.get("phase") == "CAMERA_FAULT":
                fault_on_lat.append(at - fault_start)
                fault_start = None
            buzzer = new
            cue_on = e.get("cue", "NONE") != "NONE"
        elif tag == "ALERT_FAULT":
            fault_logs.append(int(e["at_ms"]))

    if suspect_d:
        check(all(750 <= d <= 750 + tol for d in suspect_d), f"SUSPECT after closure ms={suspect_d} (750..{750 + tol})")
    if alarm_d:
        check(all(1500 <= d <= 1500 + tol for d in alarm_d), f"ALARM after closure ms={alarm_d} (1500..{1500 + tol})")
    if off_lat:
        check(all(0 <= d <= tol for d in off_lat), f"buzzer off after OPEN/ACK/FACE LOST ms={off_lat} (<= {tol})")
    check(beeps_after_ack == 0, f"no buzzer=1 after ACK in the same episode (seen {beeps_after_ack})")
    if fault_on_lat:
        check(all(0 <= d <= tol for d in fault_on_lat), f"fault pattern starts ms={fault_on_lat} (<= {tol})")
    if len(fault_logs) >= 2:
        gaps = [b - a for a, b in zip(fault_logs, fault_logs[1:])]
        check(all(abs(g - 5000) <= 200 for g in gaps), f"ALERT_FAULT every 5000 ms gaps={gaps} (+-200)")
    frames = [e for e in ev if e["tag"] == "FRAME_REPORT"]
    if frames:
        inval = sum(int(f["invalid"]) for f in frames)
        fps = [float(f["fps"]) for f in frames]
        check(inval == 0, f"camera kept running: {len(frames)} FRAME_REPORT, invalid={inval}, "
                          f"fps {min(fps):.2f}..{max(fps):.2f}")
    drops = [e for e in ev if e["tag"] == "ALERT_DROPPED"]
    health = [e for e in ev if e["tag"] == "ALERT_HEALTH"]
    if a.allow_drops:
        obs_drops = max([int(h.get("dropped_obs", 0)) for h in health] or [0])
        check(obs_drops == 0, f"no dropped observations (dropped log lines allowed: {len(drops)} ALERT_DROPPED lines)")
    else:
        check(not drops, f"no dropped alert logs/observations ({len(drops)} ALERT_DROPPED lines)")
    if health:
        gaps = [int(h["max_loop_gap_ms"]) for h in health]
        check(max(gaps) <= a.max_loop_gap_ms, f"alert loop never stalled: max gap per 5 s = {gaps} ms "
                                               f"(<= {a.max_loop_gap_ms})")
    if a.min_frame_reports:
        check(len(frames) >= a.min_frame_reports, f"FRAME_REPORT lines {len(frames)} >= {a.min_frame_reports}")
    # D-018: face lost during SUSPECT/ALARM -> silent NO_FACE, FACE_LOST_ALARM 5 s later
    lost_at = None
    lost_delays = []
    loud_no_face = 0
    for e in ev:
        if e["tag"] == "ALERT_STATE":
            if e.get("to") == "NO_FACE" and e.get("from") in ("SUSPECT", "ALARM"):
                lost_at = int(e["at_ms"])
            elif e.get("to") == "FACE_LOST_ALARM" and lost_at is not None:
                lost_delays.append(int(e["at_ms"]) - lost_at)
                lost_at = None
            elif e.get("from") == "NO_FACE":
                lost_at = None
        elif e["tag"] == "ALERT_OUTPUT" and e.get("phase") == "NO_FACE" and e.get("cue", "NONE") == "NONE":
            loud_no_face += int(e["buzzer"]) == 1  # D-019 calibration cues may play in NO_FACE
    check(loud_no_face == 0, f"NO_FACE is silent (buzzer=1 edges seen {loud_no_face})")
    if lost_delays:
        check(all(5000 <= d <= 5000 + tol for d in lost_delays), f"face-lost pattern after ms={lost_delays} "
                                                                 f"(5000..{5000 + tol})")
    # 1-minute cap: the buzzer stops by itself, LED keeps flashing, until the eyes open
    alarm_at = None
    timeout_at = None
    beeps_after_timeout = 0
    led_after_timeout = 0
    cap_delays = []
    for e in ev:
        if e["tag"] == "ALERT_STATE":
            if e.get("from") in ("ALARM", "FACE_LOST_ALARM"):
                alarm_at = None
                timeout_at = None
            if e.get("to") in ("ALARM", "FACE_LOST_ALARM"):
                alarm_at = int(e["at_ms"])
        elif e["tag"] == "ALERT_ALARM_TIMEOUT":
            timeout_at = int(e["at_ms"])
            if alarm_at is not None:
                cap_delays.append(timeout_at - alarm_at)
        elif e["tag"] == "ALERT_OUTPUT" and timeout_at is not None:
            beeps_after_timeout += int(e["buzzer"]) == 1
            led_after_timeout += int(e["led"]) == 1
    if cap_delays:
        check(all(60000 <= d <= 60000 + tol for d in cap_delays), f"alarm stops by itself after ms={cap_delays} "
                                                                  f"(60000..{60000 + tol})")
        check(beeps_after_timeout == 0, f"no beep after the 1 minute cap (seen {beeps_after_timeout})")
        check(led_after_timeout > 0, f"LED keeps flashing after the cap ({led_after_timeout} LED on edges)")
    alarms = [e for e in ev if e["tag"] == "ALERT_STATE" and e.get("to") == "ALARM"]
    print(f"ALARM transitions: {len(alarms)} at_ms={[int(x['at_ms']) for x in alarms]}")
    print("ALERT_CHECK", "PASS" if ok else "FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
