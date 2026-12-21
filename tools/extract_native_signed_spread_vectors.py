#!/usr/bin/env python3
"""Validate directly captured signed-spread vectors and freeze canonical TSV.

Expected results are independently recomputed in Python with explicit uint32
wraparound, signed 32-bit division toward zero, binary32 rounding, and sqrtf.
This extraction tool never loads or calls ViEngine.dll.
"""

from __future__ import annotations

import hashlib
import math
import re
import struct
import sys
from pathlib import Path

MASK = 0xFFFFFFFF
SIGN = 0x80000000
HEADER = b"case\tcount\tinput_le_hex\tresult_le_hex\n"


def signed32(word: int) -> int:
    word &= MASK
    return word - (1 << 32) if word >= SIGN else word


def trunc_div_signed(numerator: int, positive_denominator: int) -> int:
    """Signed integer idiv truncates toward zero; denominator is positive."""
    if numerator < 0:
        return -((-numerator) // positive_denominator)
    return numerator // positive_denominator


def f32(value: float) -> float:
    return struct.unpack("<f", struct.pack("<f", value))[0]


def expected_result(values: list[int]) -> tuple[int, dict[str, int | bool | None]]:
    count = len(values)
    half = count // 2
    sum_word = sum(value & MASK for value in values) & MASK
    mean_numerator = (sum_word + half) & MASK
    mean = trunc_div_signed(signed32(mean_numerator), count)

    squared_sum = 0
    for value in values:
        delta = (mean - value) & MASK
        squared_sum = (squared_sum + ((delta * delta) & MASK)) & MASK

    variance_numerator = (squared_sum + half) & MASK
    signed_variance = signed32(variance_numerator)
    quotient = trunc_div_signed(signed_variance, count)
    details: dict[str, int | bool | None] = {
        "sum_word": sum_word,
        "mean": mean,
        "squared_sum": squared_sum,
        "variance_numerator": variance_numerator,
        "quotient": quotient,
        "negative_quotient": quotient < 0,
        "sqrt_f32": None,
        "biased_f32": None,
    }
    if quotient < 0:
        return SIGN, details

    quotient_f32 = f32(float(quotient))
    root_f32 = f32(math.sqrt(quotient_f32))
    biased_f32 = f32(root_f32 + f32(0.5))
    details["sqrt_f32"] = struct.unpack("<I", struct.pack("<f", root_f32))[0]
    details["biased_f32"] = struct.unpack("<I", struct.pack("<f", biased_f32))[0]
    if not (0.0 <= biased_f32 < 4294967296.0):
        raise ValueError("rounded binary32 result outside the cvttss2si int32 range")
    return int(biased_f32) & MASK, details


def main() -> int:
    if len(sys.argv) != 3:
        print("usage: extract_native_signed_spread_vectors.py RAW_TSV OUT_TSV", file=sys.stderr)
        return 64
    raw_path, output_path = map(Path, sys.argv[1:])
    raw = raw_path.read_bytes()
    if not raw.startswith(HEADER):
        print("raw capture has a missing or unexpected header", file=sys.stderr)
        return 1
    try:
        text = raw[len(HEADER):].decode("ascii")
    except UnicodeDecodeError as exc:
        print(f"raw capture is not ASCII: {exc}", file=sys.stderr)
        return 1
    if not text or not text.endswith("\n") or "\r" in text:
        print("raw capture must be LF-terminated with no blank or CR line", file=sys.stderr)
        return 1
    cases: set[str] = set()
    input_words = 0
    finite_results = 0
    indefinite_results = 0
    zero_results = 0
    one_results = 0
    for line_number, line in enumerate(text.splitlines(), 1):
        fields = line.split("\t")
        if len(fields) != 4:
            print(f"line {line_number}: expected four fields", file=sys.stderr)
            return 1
        name, count_text, input_hex, actual_hex = fields
        if not re.fullmatch(r"[a-z][a-z0-9_]*", name) or name in cases:
            print(f"line {line_number}: invalid or duplicate case name", file=sys.stderr)
            return 1
        cases.add(name)
        try:
            count = int(count_text)
        except ValueError:
            print(f"{name}: invalid count", file=sys.stderr)
            return 1
        if count < 1 or count > SIGN - 1 or str(count) != count_text:
            print(f"{name}: count outside positive int32 or noncanonical", file=sys.stderr)
            return 1
        if (
            len(input_hex) != count * 8
            or len(actual_hex) != 8
            or not re.fullmatch(r"[0-9a-f]+", input_hex)
            or not re.fullmatch(r"[0-9a-f]{8}", actual_hex)
        ):
            print(f"{name}: invalid or noncanonical little-endian word hex", file=sys.stderr)
            return 1
        input_bytes = bytes.fromhex(input_hex)
        actual_bytes = bytes.fromhex(actual_hex)
        values = list(struct.unpack(f"<{count}i", input_bytes))
        actual_word = struct.unpack("<I", actual_bytes)[0]
        expected_word, details = expected_result(values)
        if actual_word != expected_word:
            print(
                f"{name}: mismatch native={actual_word:08x} independent={expected_word:08x} details={details}",
                file=sys.stderr,
            )
            return 1
        input_words += count
        if actual_word == SIGN:
            indefinite_results += 1
        else:
            finite_results += 1
            if actual_word == 0:
                zero_results += 1
            elif actual_word == 1:
                one_results += 1
    if not cases:
        print("raw capture has no cases", file=sys.stderr)
        return 1
    output_bytes = raw
    output_path.write_bytes(output_bytes)
    print(
        f"native_rows={len(cases)} input_words={input_words} finite_results={finite_results} "
        f"indefinite_int32_min={indefinite_results} zero_results={zero_results} one_results={one_results} "
        f"independent_mismatches=0 bytes={len(output_bytes)} sha256={hashlib.sha256(output_bytes).hexdigest()}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
