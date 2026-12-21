#!/usr/bin/env python3
"""Freeze raw P16 integer histograms and the native P16 float32 result.

The raw histogram (GetStatHist, id 123 in the benchmark configuration) is
different from the normalized floating-point getter view.  Each input JSON is
from one native process; separate captures are kept because dynamic P16
changes between native sessions.
"""
import json
import pathlib
import struct
import sys


def main() -> int:
    if len(sys.argv) < 4:
        print("usage: extract_native_comfort_vectors.py out.tsv capture1.json [capture2.json ...]")
        return 2
    output = [
        "# Native GetStatHist(id=123) integer histograms -> native P16 result[224].f1.",
        "# expected is the original float32 bit pattern; raw columns are unsigned integer counts.",
        "capture\traw_count\tsum\tnonzero\texpected_f32_bits\traw[0..255]",
    ]
    for filename in sys.argv[2:]:
        capture = json.loads(pathlib.Path(filename).read_text(encoding="utf-8"))
        matches = [h for h in capture["histograms"] if h["id"] == 123]
        if len(matches) != 1:
            raise ValueError(f"{filename}: need exactly one raw histogram with id 123")
        raw = matches[0]["raw_values"]
        if len(raw) != 256 or any(type(v) is not int or v < 0 for v in raw):
            raise ValueError(f"{filename}: raw histogram must have 256 nonnegative integers")
        target = float(capture["results"][224]["f1"])
        bits = struct.unpack("<I", struct.pack("<f", target))[0]
        name = pathlib.Path(filename).stem
        output.append("\t".join(map(str, [name, len(raw), sum(raw), sum(v != 0 for v in raw), bits,
                                           *raw])))
    pathlib.Path(sys.argv[1]).write_text("\n".join(output) + "\n", encoding="utf-8", newline="\n")
    print(f"wrote {len(sys.argv) - 2} native P16 capture(s)")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
