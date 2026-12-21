#!/usr/bin/env python3
"""Validate guarded native histogram captures and freeze canonical vectors.

The independent oracle uses Python's binary64 representation and round() on
exact binary32 inputs.  It does not call the portable C++ implementation.
"""
import argparse
import hashlib
import math
import struct
from pathlib import Path


def word(little_endian_hex):
    return int.from_bytes(bytes.fromhex(little_endian_hex), "little")


def native_histogram(input_bytes, bins):
    if len(input_bytes) % 4:
        raise ValueError("input is not a float word stream")
    values = struct.unpack("<%df" % (len(input_bytes) // 4), input_bytes)
    expected = [0] * bins
    for value in values:
        if not math.isfinite(value) or value >= 2147483648.0 or value < -2147483648.0:
            continue
        # All binary32 numbers are exact binary64 values.  Python's round is
        # nearest-even and returns an unbounded integer, not a wrapped word.
        converted = round(value)
        unsigned_word = converted & 0xffffffff
        if unsigned_word < bins:
            expected[unsigned_word] += 1
    return expected


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("raw", type=Path)
    parser.add_argument("frozen", type=Path)
    args = parser.parse_args()
    raw = args.raw.read_bytes()
    # The MSVC C runtime writes stdout in text mode; frozen data is LF-only.
    normalized = raw.replace(b"\r\n", b"\n")
    if b"\r" in normalized or not normalized.endswith(b"\n"):
        raise SystemExit("raw must use CRLF or LF row endings")
    lines = normalized.decode("ascii").splitlines()
    header = "name\trows\tcols\tbins\tinput_hex\tinitial_hex\toutput_hex"
    output_lines = [header]
    names = set()
    checked_words = 0
    checked_input_bytes = 0
    changed_bins = 0
    max_bin_index = 0
    for number, line in enumerate(lines, 1):
        fields = line.split("\t")
        if len(fields) != 7:
            raise ValueError("row %d: expected seven columns" % number)
        name, rows_text, cols_text, bins_text, inputs, initial_hex, outputs = fields
        if not name or name in names:
            raise ValueError("row %d: missing or duplicate case name" % number)
        if any(not s.isascii() or not s.isdigit() for s in (rows_text, cols_text, bins_text)):
            raise ValueError("row %d: integers are not unsigned decimal" % number)
        rows, cols, bins = map(int, (rows_text, cols_text, bins_text))
        if not (1 <= bins <= 32767) or rows * cols > 0x7fffffff:
            raise ValueError("row %d: unsupported rows/cols/bins" % number)
        count = rows * cols
        if count % 8:
            raise ValueError("row %d: native vector count is not a multiple of eight" % number)
        if count == 0:
            if inputs != "-":
                raise ValueError("row %d: empty stream must be represented by '-'" % number)
            input_bytes = b""
        else:
            if inputs == "-" or inputs != inputs.lower() or len(inputs) != count * 8:
                raise ValueError("row %d: input hex length/case mismatch" % number)
            input_bytes = bytes.fromhex(inputs)
        for label, s in (("initial", initial_hex), ("output", outputs)):
            if s != s.lower() or len(s) != bins * 8:
                raise ValueError("row %d: %s hex length/case mismatch" % (number, label))
        initial = [word(initial_hex[i:i + 8]) for i in range(0, len(initial_hex), 8)]
        actual = [word(outputs[i:i + 8]) for i in range(0, len(outputs), 8)]
        expected = native_histogram(input_bytes, bins)
        if actual != expected:
            mismatch = next(i for i, (a, b) in enumerate(zip(actual, expected)) if a != b)
            raise ValueError("row %s: mismatch at bin %d: native=%d expected=%d" %
                             (name, mismatch, actual[mismatch], expected[mismatch]))
        if sum(actual) > count:
            raise ValueError("row %s: histogram exceeds sample count" % name)
        # The native leaf must clear every bin, including guard-adjacent end bins.
        if len(initial) != bins:
            raise ValueError("row %s: initializer length changed" % name)
        names.add(name)
        checked_words += bins
        checked_input_bytes += len(input_bytes)
        changed_bins += sum(a != b for a, b in zip(actual, initial))
        for i, value in enumerate(actual):
            if value:
                max_bin_index = max(max_bin_index, i)
        output_lines.append(line)
    canonical = ("\n".join(output_lines) + "\n").encode("ascii")
    args.frozen.write_bytes(canonical)
    print("native_rows=%d histogram_words=%d input_words=%d changed_bins=%d "
          "highest_populated_bin=%d output_bytes=%d sha256=%s" %
          (len(lines), checked_words, checked_input_bytes // 4, changed_bins,
           max_bin_index, len(canonical), hashlib.sha256(canonical).hexdigest()))


if __name__ == "__main__":
    main()
