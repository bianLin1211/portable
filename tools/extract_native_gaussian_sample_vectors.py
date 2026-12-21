#!/usr/bin/env python3
"""Validate a direct native Gaussian-sample capture and freeze its TSV.

This is research tooling only.  It uses Python's standard library and an
explicit binary32 rounding after every multiply and add; it never loads a
native library or supplies the portable implementation.
"""

from __future__ import annotations

import argparse
import hashlib
import math
from pathlib import Path
import struct


COLUMNS = [
    "case", "width", "height", "x", "y", "kernel_width", "kernel_height",
    "subtract", "output_mode", "radius_bits", "source_bits", "weights_bits",
    "original_bits", "value_bits",
]


def round_f32(value: float) -> float:
    return struct.unpack(">f", struct.pack(">f", value))[0]


def bits_f32(value: float) -> int:
    return struct.unpack(">I", struct.pack(">f", value))[0]


def words(hex_text: str) -> list[float]:
    if not hex_text or len(hex_text) % 8:
        raise ValueError("invalid binary32 hex length")
    result = []
    for pos in range(0, len(hex_text), 8):
        chunk = hex_text[pos:pos + 8]
        if any(c not in "0123456789abcdef" for c in chunk):
            raise ValueError("non-lowercase hexadecimal word")
        value = struct.unpack(">f", bytes.fromhex(chunk))[0]
        if not math.isfinite(value):
            raise ValueError("fixture word is not finite")
        result.append(value)
    return result


def parse_integer(text: str, minimum: int, maximum: int) -> int:
    if not text or (text[0] == "-" and text[1:].isdigit() is False):
        raise ValueError("invalid integer")
    value = int(text, 10)
    if not minimum <= value <= maximum or str(value) != text:
        raise ValueError("integer outside fixture domain")
    return value


def extract(raw_path: Path, output_path: Path) -> tuple[int, int]:
    data = raw_path.read_bytes()
    lines = data.decode("ascii").splitlines()
    if not lines or lines[0].split("\t") != COLUMNS:
        raise ValueError("unexpected native capture header")
    names: set[str] = set()
    checked_words = 0
    for line in lines[1:]:
        fields = line.split("\t")
        if len(fields) != len(COLUMNS):
            raise ValueError("unexpected native capture column count")
        c = dict(zip(COLUMNS, fields))
        name = c["case"]
        if not name or name in names:
            raise ValueError("empty or duplicate case name")
        names.add(name)
        width = parse_integer(c["width"], 1, 2 ** 31 - 1)
        height = parse_integer(c["height"], 1, 2 ** 31 - 1)
        x = parse_integer(c["x"], 0, width - 1)
        y = parse_integer(c["y"], 0, height - 1)
        kw = parse_integer(c["kernel_width"], 1, width)
        kh = parse_integer(c["kernel_height"], 1, height)
        if width * height > 2 ** 31 - 1 or width + kw > 2 ** 31 - 1 or height + kh > 2 ** 31 - 1:
            raise ValueError("dimensions outside supported sampling domain")
        if c["subtract"] not in ("true", "false") or c["output_mode"] not in ("ptr", "null"):
            raise ValueError("invalid mode")
        if c["radius_bits"] == "-":
            if name.startswith("native_gauss_") or name.startswith("full_frame_"):
                raise ValueError("generated-weight case is missing its radius")
        else:
            value = words(c["radius_bits"])
            if c["radius_bits"] != c["radius_bits"].lower() or bits_f32(value[0]) == 0:
                raise ValueError("invalid generated-weight radius")
        subtract = c["subtract"] == "true"
        source = words(c["source_bits"])
        weights = words(c["weights_bits"])
        if len(source) != width * height or len(weights) != kw * kh:
            raise ValueError("fixture buffer length mismatch")
        checked_words += len(source) + len(weights)

        # The disassembly computes a clamped top-left, then a row-major dot
        # product with a separate binary32 rounding at each mulss and addss.
        left = max(0, x - kw // 2)
        top = max(0, y - kh // 2)
        left = left if left + kw <= width else width - kw
        top = top if top + kh <= height else height - kh
        if not (0 <= left <= width - kw and 0 <= top <= height - kh):
            raise ValueError("unexpected patch location")
        accumulator = 0.0
        for row in range(kh):
            for column in range(kw):
                product = round_f32(source[(top + row) * width + left + column] *
                                    weights[row * kw + column])
                if not math.isfinite(product):
                    raise ValueError("non-finite fixture product")
                accumulator = round_f32(accumulator + product)
                if not math.isfinite(accumulator):
                    raise ValueError("non-finite fixture running sum")

        if c["output_mode"] == "ptr":
            original = words(c["original_bits"])
            if len(original) != 1 or bits_f32(original[0]) != bits_f32(source[y * width + x]):
                raise ValueError("native original-pixel output disagrees with source")
            checked_words += 1
        elif c["original_bits"] != "-":
            raise ValueError("null native output unexpectedly has original bits")

        if subtract:
            result = round_f32(source[y * width + x] - accumulator)
            if not math.isfinite(result):
                raise ValueError("non-finite fixture difference")
        else:
            result = accumulator
        expected = bits_f32(result)
        if len(c["value_bits"]) != 8 or int(c["value_bits"], 16) != expected:
            raise ValueError(f"native arithmetic mismatch: {name} expected={expected:08x} captured={c['value_bits']}")

    if not names:
        raise ValueError("empty capture")
    output_path.write_bytes(data)
    return len(names), checked_words


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("raw", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    rows, checked = extract(args.raw, args.output)
    frozen = args.output.read_bytes()
    print(f"rows={rows} independently_checked_words={checked} "
          f"bytes={len(frozen)} sha256={hashlib.sha256(frozen).hexdigest()}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
