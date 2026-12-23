"""Check that a build is the normal firmware: no bench option in its sdkconfig, no bench text in the binary.

Usage: python tools/check_production_binary.py build/ov3660_bringup.elf build/ov3660_bringup.map sdkconfig"""

import argparse
import re
from pathlib import Path

# every option that must be off in a firmware that watches a driver
BENCH_OPTIONS = (
    "FAULT_INJECTION",
    "DETECT_FAULT_MODEL_INIT",
    "DETECT_FAULT_GARBLED",
    "SILENT_BENCH",
    "DETECT_EVAL",
    "DETECT_EVAL_CAPTURE",
    "DETECT_INJECT",
    "EYE_COMPARE",
    "VIEW_BENCH",
    "LIVE_PREVIEW",
    "FPS_BENCHMARK",
    "PIN_PROBE",
)
# texts that exist only in bench code
ELF_MARKERS = (
    b"FAULT_SCENARIO",
    b"RECOVERY_TRIGGER",
    b"WORKER_DELAY",
    b"ALERT_SILENT_BENCH",
    b"EVAL_CROP",
    b"EVAL_START",
    b"INJ_RESULT",
    b"VIEW_CHECK",
)
MAP_MARKERS = (b"FAULT_SCENARIO", b"RECOVERY_TRIGGER", b"WORKER_DELAY")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("elf", type=Path)
    parser.add_argument("map_file", type=Path)
    parser.add_argument("sdkconfig", type=Path)
    args = parser.parse_args()

    on = set(re.findall(r"^CONFIG_BRINGUP_(\w+)=y", args.sdkconfig.read_text(encoding="utf-8"), re.M))
    clean = True
    for option in BENCH_OPTIONS:
        ok = option not in on
        print(f"{args.sdkconfig.name}: {option} off={ok}")
        clean &= ok
    for path, markers in ((args.elf, ELF_MARKERS), (args.map_file, MAP_MARKERS)):
        content = path.read_bytes()
        for marker in markers:
            absent = marker not in content
            print(f"{path.name}: {marker.decode()} absent={absent}")
            clean &= absent
    print("PRODUCTION_BINARY PASS" if clean else "PRODUCTION_BINARY FAIL")
    return 0 if clean else 1


if __name__ == "__main__":
    raise SystemExit(main())
