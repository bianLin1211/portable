#!/usr/bin/env python3
"""Validate native Aura interior-centroid captures and freeze canonical TSV.

Research output comes from ViAuraInteriorCentroidOracle.exe calling the vendor
ViEngine.dll leaf at RVA 0x355390.  This script uses only the Python standard
library and does not load or invoke the portable implementation.
"""
from __future__ import annotations

import argparse
import hashlib
import struct
from pathlib import Path

HEADER = (
    "case\tstride_words\tsource_width\tout_mode\tinput_hex\treturned\t"
    "out_bits\tguard_ok"
)
ROWS = 48
FIRST_COLUMN = 3
LAST_COLUMN = 56
SENTINEL_BITS = 0xA5A5A55A


def parse_decimal(text: str, *, name: str) -> int:
    if not text or text != text.strip():
        raise ValueError(f"blank or padded decimal {name}")
    if text.startswith(("+", "-")):
        digits = text[1:]
        if name != "returned" and text.startswith("-"):
            raise ValueError(f"negative {name}")
    else:
        digits = text
    if not digits or not digits.isascii() or not digits.isdigit():
        raise ValueError(f"non-decimal {name}: {text!r}")
    value = int(text, 10)
    if not -(1 << 31) <= value < (1 << 31):
        raise ValueError(f"outside int32 {name}: {value}")
    return value


def parse_bits(text: str, name: str) -> int:
    if len(text) != 8 or any(c not in "0123456789abcdef" for c in text):
        raise ValueError(f"invalid lower-case 8-digit hex {name}: {text!r}")
    return int(text, 16)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("raw", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    raw = args.raw.read_bytes()
    try:
        text = raw.decode("ascii")
    except UnicodeDecodeError as exc:
        raise ValueError("native capture is not ASCII") from exc
    if text.count("\r\n") == 0 or text.replace("\r\n", "").find("\n") >= 0:
        raise ValueError("expected consistent CRLF native capture")
    lines = text.replace("\r\n", "\n").splitlines()
    if not lines or lines[0] != HEADER:
        raise ValueError("unexpected native capture header")
    names: set[str] = set()
    canonical = [HEADER]
    ptr_calls = 0
    null_calls = 0
    zero_count = 0
    changed = 0
    distinct_widths: set[int] = set()
    distinct_strides: set[int] = set()
    checked_words = 0
    max_sum = 0
    max_count = 0
    for line in lines[1:]:
        fields = line.split("\t")
        if len(fields) != 8:
            raise ValueError(f"expected 8 columns, got {len(fields)}: {line[:100]!r}")
        case, stride_text, width_text, mode, grid_hex, ret_text, out_hex, guard = fields
        if not case or case in names or any(c.isspace() for c in case):
            raise ValueError(f"invalid or duplicate case {case!r}")
        names.add(case)
        stride = parse_decimal(stride_text, name="stride_words")
        width = parse_decimal(width_text, name="source_width")
        returned = parse_decimal(ret_text, name="returned")
        if stride < 57 or width < 0:
            raise ValueError(f"unsupported captured parameters: {case}")
        if mode not in ("ptr", "null"):
            raise ValueError(f"invalid out_mode: {mode}")
        out_bits = parse_bits(out_hex, "out_bits")
        if grid_hex != grid_hex.lower() or len(grid_hex) != ROWS * stride * 8:
            raise ValueError(f"unexpected grid representation: {case}")
        if any(c not in "0123456789abcdef" for c in grid_hex):
            raise ValueError(f"invalid grid hex: {case}")
        packed = bytes.fromhex(grid_hex)
        if len(packed) != ROWS * stride * 4:
            raise ValueError(f"grid byte length mismatch: {case}")
        if guard != "1":
            raise ValueError(f"native guard assertion failed: {case}")

        values = struct.unpack(f"<{ROWS * stride}I", packed)
        count = 0
        total = 0
        for row in range(ROWS):
            base = row * stride
            for column in range(FIRST_COLUMN, LAST_COLUMN + 1):
                if values[base + column] != 0:
                    count += 1
                    total += column
        expected_returned = 0 if count == 0 else (total + count // 2) // count
        if count == 0:
            zero_count += 1
            expected_out = 0 if mode == "ptr" else SENTINEL_BITS
        else:
            if mode == "ptr":
                scaled = (width * total) // (count * 60) + width // 120
                if not 0 <= scaled < (1 << 31):
                    raise ValueError(f"scaled output outside int32: {case}")
                expected_out = scaled
            else:
                expected_out = SENTINEL_BITS
            changed += 1
        if returned != expected_returned or out_bits != expected_out:
            raise ValueError(
                f"independent formula mismatch: {case}: count={count} sum={total} "
                f"width={width} returned={returned}/{expected_returned} "
                f"out={out_bits:08x}/{expected_out:08x}"
            )
        if mode == "ptr":
            ptr_calls += 1
        else:
            null_calls += 1
        distinct_widths.add(width)
        distinct_strides.add(stride)
        checked_words += ROWS * stride
        max_sum = max(max_sum, total)
        max_count = max(max_count, count)
        canonical.append("\t".join((
            case, str(stride), str(width), mode, grid_hex,
            str(expected_returned), f"{expected_out:08x}", "1",
        )))

    if len(canonical) - 1 != 31:
        raise ValueError(f"unexpected captured case count: {len(canonical) - 1}")
    frozen = ("\n".join(canonical) + "\n").encode("ascii")
    if args.output is not None:
        args.output.write_bytes(frozen)
    print(
        f"rows={len(canonical) - 1} ptr_calls={ptr_calls} null_calls={null_calls} "
        f"zero_count_cases={zero_count} nonzero_count_cases={changed} "
        f"distinct_widths={len(distinct_widths)} distinct_strides={len(distinct_strides)} "
        f"grid_words_checked={checked_words} max_count={max_count} max_column_sum={max_sum} "
        f"canonical_bytes={len(frozen)} "
        f"sha256={hashlib.sha256(frozen).hexdigest()} algebra_mismatches=0"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
