"""Recompute benchmark FPS from raw UART counts; optionally render synthetic bars."""
import argparse
import json
from pathlib import Path
import re


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("--patterns-dir", type=Path)
    args = parser.parse_args()
    lines = args.log.read_text(encoding="utf-8").splitlines()
    results = []
    patterns = {}
    for line in lines:
        if "fpsbench: RESULT " in line:
            fields = dict(re.findall(r"(\w+)=([^\s]+)", line.split("RESULT ", 1)[1]))
            count, elapsed = int(fields["valid"]), int(fields["elapsed_us"])
            recalculated = count * 1_000_000 / elapsed
            if abs(recalculated - float(fields["fps"])) > 0.001:
                raise ValueError(f"FPS arithmetic mismatch: {line}")
            fields["recalculated_fps"] = round(recalculated, 6)
            results.append(fields)
        match = re.search(r"PATTERN_ROW name=(\S+) y=(\d+) hex=([0-9a-f]+)$", line)
        if match:
            name, y, data = match.groups()
            rows = patterns.setdefault(name, {})
            if int(y) in rows:
                raise ValueError(f"Duplicate pattern row: {name} {y}")
            rows[int(y)] = bytes.fromhex(data)
    if not results or not any("fpsbench: DONE" in line for line in lines):
        raise ValueError("Incomplete benchmark: no results or missing DONE marker")
    if args.patterns_dir:
        from PIL import Image
        args.patterns_dir.mkdir(parents=True, exist_ok=True)
        for name, rows in patterns.items():
            if set(rows) != set(range(60)) or any(len(row) != 160 for row in rows.values()):
                raise ValueError(f"Incomplete synthetic pattern: {name}")
            pixels = []
            for y in range(60):
                for x in range(80):
                    # Camera RGB565 wire bytes are most-significant byte first.
                    value = int.from_bytes(rows[y][2*x:2*x+2], "big")
                    pixels.append(((value >> 11)*255//31, ((value >> 5)&63)*255//63, (value&31)*255//31))
            im = Image.new("RGB", (80, 60))
            im.putdata(pixels)
            im.resize((640, 480), Image.Resampling.NEAREST).save(args.patterns_dir / f"{name}.png")
    print(json.dumps({"results": results, "synthetic_patterns": list(patterns)}, indent=2))


if __name__ == "__main__":
    main()
