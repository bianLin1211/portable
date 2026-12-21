#!/usr/bin/env python3
"""Validate the vendor Gaussian capture and freeze its binary32 words.

The research oracle is Windows-only.  This script uses only Python's
standard library and independently repeats the binary32/binary64 operations
recorded in the native function; it never loads the DLL.
"""
import math
import struct
import sys
from pathlib import Path

HEADER = "case\twidth\theight\tradius_bits\toutput_hex"
PI_DOUBLE = 3.141592653589793


def f32(value):
    return struct.unpack("<f", struct.pack("<f", value))[0]


def float_bits(value):
    return struct.unpack("<I", struct.pack("<f", value))[0]


def reconstruct(width, height, radius):
    two_r = f32(f32(radius + radius) * radius)
    factor = f32(float(two_r) * PI_DOUBLE)
    weights = []
    total = 0.0
    for row in range(height):
        row_square = (row * row) & 0xFFFFFFFF
        for column in range(width):
            distance = (row_square + column * column) & 0xFFFFFFFF
            negative = (-distance) & 0xFFFFFFFF
            as_integer = struct.unpack("<i", struct.pack("<I", negative))[0]
            argument = f32(f32(float(as_integer)) / two_r)
            exponential = f32(math.exp(argument))
            weight = f32(exponential / factor)
            weights.append(weight)
            total = f32(total + weight)
    return [float_bits(f32(weight / total)) for weight in weights]


def main():
    if len(sys.argv) != 3:
        raise SystemExit("usage: extract_native_gaussian_vectors.py RAW OUTPUT")
    data = Path(sys.argv[1]).read_bytes()
    text = data.decode("utf-16" if data[:2] == b"\xff\xfe" else "utf-8")
    lines = text.splitlines()
    if not lines or lines[0] != "case\twidth\theight\tradius_bits\tactual_width\tactual_height\toutput_hex":
        raise ValueError("unexpected raw header")
    output = [HEADER]
    seen = set()
    for line in lines[1:]:
        fields = line.split("\t")
        if len(fields) != 7:
            raise ValueError("unexpected field count")
        name, width_text, height_text, radius_text, aw_text, ah_text, output_hex = fields
        if not name or name in seen:
            raise ValueError("empty or duplicate case name")
        seen.add(name)
        width, height = int(width_text), int(height_text)
        if width <= 0 or height <= 0 or int(aw_text) != width or int(ah_text) != height:
            raise ValueError("unexpected native dimensions")
        if len(radius_text) != 8 or radius_text != radius_text.lower():
            raise ValueError("invalid radius bits")
        radius = struct.unpack("<f", struct.pack("<I", int(radius_text, 16)))[0]
        if not (math.isfinite(radius) and radius > 0.0):
            raise ValueError("oracle domain expects positive finite radius")
        raw_words = bytes.fromhex(output_hex)
        if len(raw_words) != width * height * 4 or output_hex != output_hex.lower():
            raise ValueError("invalid native output length or spelling")
        expected = reconstruct(width, height, radius)
        actual = struct.unpack("<%dI" % (width * height), raw_words)
        if tuple(expected) != actual:
            raise ValueError("binary32 algebra disagrees for " + name)
        output.append("\t".join((name, str(width), str(height), radius_text, output_hex)))
    Path(sys.argv[2]).write_text("\n".join(output) + "\n", encoding="utf-8", newline="\n")
    print("rows=%d words=%d independent_binary32_mismatches=0" %
          (len(output) - 1, sum(len(line.split("\t")[4]) // 8 for line in output[1:])))


if __name__ == "__main__":
    main()
