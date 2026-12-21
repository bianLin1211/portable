#!/usr/bin/env python3
"""Validate directly captured 48x60 uint32 threshold vectors and freeze them.

The expected matrix is independently derived from the documented native
arithmetic.  This script does not load or call ViEngine.dll itself.
"""

from __future__ import annotations

import hashlib
import struct
import sys
from pathlib import Path


ROWS = 48
WIDTH = 60
MASK = 0xFFFFFFFF
MAGIC = 0x6C16C16D


def threshold_magic(total: int) -> tuple[int, int]:
    tripled = (total * 3) & MASK
    high = (tripled * MAGIC) >> 32
    formula = (((((tripled - high) & MASK) >> 1) + high) & MASK) >> 13
    return tripled // 11520, formula


def main() -> int:
    if len(sys.argv) != 3:
        print("usage: extract_native_aura_threshold_vectors.py RAW_TSV OUT_TSV", file=sys.stderr)
        return 64
    raw_path, output_path = map(Path, sys.argv[1:])
    raw = raw_path.read_bytes()
    try:
        text = raw.decode("ascii")
    except UnicodeDecodeError as exc:
        print(f"raw capture is not ASCII: {exc}", file=sys.stderr)
        return 1
    cases: set[str] = set()
    output_lines = ["case\tstride_words\tinput_hex\toutput_hex"]
    details: list[str] = []
    for line_number, line in enumerate(text.splitlines(), 1):
        fields = line.split("\t")
        if len(fields) != 4:
            print(f"line {line_number}: expected four fields", file=sys.stderr)
            return 1
        name, stride_text, input_hex, actual_hex = fields
        if not name or name in cases:
            print(f"line {line_number}: empty or duplicate case", file=sys.stderr)
            return 1
        cases.add(name)
        try:
            stride = int(stride_text)
            input_bytes = bytes.fromhex(input_hex)
            actual_bytes = bytes.fromhex(actual_hex)
        except ValueError as exc:
            print(f"{name}: invalid numeric or hex field: {exc}", file=sys.stderr)
            return 1
        if stride < WIDTH:
            print(f"{name}: stride {stride} below {WIDTH}", file=sys.stderr)
            return 1
        words = stride * ROWS
        if len(input_bytes) != words * 4 or len(actual_bytes) != words * 4:
            print(f"{name}: matrix length mismatch", file=sys.stderr)
            return 1
        if input_hex != input_hex.lower() or actual_hex != actual_hex.lower():
            print(f"{name}: capture hex is not canonical lowercase", file=sys.stderr)
            return 1
        values = list(struct.unpack(f"<{words}I", input_bytes))
        actual = struct.unpack(f"<{words}I", actual_bytes)
        expected = values.copy()
        total = 0
        for row in range(ROWS):
            base = row * stride
            for column in range(WIDTH):
                index = base + column
                if column < 6 or column >= 54:
                    expected[index] = 0
                else:
                    total = (total + expected[index]) & MASK
            for column in range(WIDTH, stride):
                if actual[base + column] != values[base + column]:
                    print(f"{name}: padding changed at row {row} column {column}", file=sys.stderr)
                    return 1
        division, threshold = threshold_magic(total)
        if division != threshold:
            print(f"{name}: threshold magic differs from unsigned division", file=sys.stderr)
            return 1
        cleared_active = 0
        for row in range(ROWS):
            base = row * stride
            for column in range(WIDTH):
                index = base + column
                if expected[index] < threshold:
                    if expected[index] != 0:
                        cleared_active += 1
                    expected[index] = 0
        if tuple(expected) != actual:
            mismatch = next(i for i, (a, b) in enumerate(zip(expected, actual)) if a != b)
            print(
                f"{name}: native mismatch at word {mismatch}, stride {stride}: "
                f"expected {expected[mismatch]:08x}, actual {actual[mismatch]:08x}",
                file=sys.stderr,
            )
            return 1
        details.append(
            f"{name} stride={stride} words={words} sum32={total:08x} tripled32={((total * 3) & MASK):08x} "
            f"threshold={threshold} active_cleared={cleared_active}"
        )
        output_lines.append(f"{name}\t{stride}\t{input_hex}\t{actual_hex}")
    if len(output_lines) == 1:
        print("raw capture has no cases", file=sys.stderr)
        return 1
    output_bytes = ("\n".join(output_lines) + "\n").encode("ascii")
    output_path.write_bytes(output_bytes)
    print(f"native_rows={len(cases)} output_bytes={len(output_bytes)} sha256={hashlib.sha256(output_bytes).hexdigest()}")
    print("\n".join(details))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
