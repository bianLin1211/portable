#!/usr/bin/env python3
"""Verify and freeze direct observations of ViEngine RVA 0x180386280.

The oracle only records native calls.  This script independently models the
observable sequential word update, checks every output word (including guard
words), and writes a canonical LF-terminated TSV for the portable regression.
It does not load ViEngine.dll and does not call portable C++ code.
"""

from __future__ import annotations

import hashlib
import struct
import sys
from pathlib import Path


GUARD = 0xA5A5A55A
GUARD_WORDS = 16
MASK = 0xFFFFFFFF
HEADER = (
    "case\twidth\theight\tsource_offset_words\tcount_offset_words"
    "\tinput_hex\toutput_hex"
)


def unsigned_decimal(text: str) -> int:
    if not text.isascii() or not text.isdigit():
        raise ValueError("not unsigned decimal")
    value = int(text)
    if str(value) != text:
        raise ValueError("not canonical decimal")
    return value


def signed_decimal(text: str) -> int:
    if not text.isascii():
        raise ValueError("not ASCII decimal")
    value = int(text)
    if str(value) != text or not -(1 << 31) <= value < (1 << 31):
        raise ValueError("not canonical signed int32")
    return value


def main() -> int:
    if len(sys.argv) != 3:
        print(
            "usage: extract_native_nonzero_column_vectors.py RAW_TSV OUT_TSV",
            file=sys.stderr,
        )
        return 64
    raw_path, output_path = map(Path, sys.argv[1:])
    raw = raw_path.read_bytes()
    try:
        text = raw.decode("ascii")
    except UnicodeDecodeError as exc:
        print(f"raw capture is not ASCII: {exc}", file=sys.stderr)
        return 1
    lines = text.splitlines()
    if not lines or lines[0] != HEADER:
        print("unexpected raw header", file=sys.stderr)
        return 1

    cases: set[str] = set()
    output_lines = [HEADER]
    total_words = 0
    changed_words = 0
    positive_cases = 0
    zero_cases = 0
    negative_cases = 0
    overlapping_cases = 0
    increments = 0
    wraps = 0
    max_row_nonzero = 0
    full_frame_width = 0
    full_frame_height = 0
    details: list[str] = []

    for line_number, line in enumerate(lines[1:], 2):
        fields = line.split("\t")
        if len(fields) != 7:
            print(f"line {line_number}: expected seven fields", file=sys.stderr)
            return 1
        (
            name,
            width_text,
            height_text,
            source_text,
            count_text,
            input_hex,
            actual_hex,
        ) = fields
        if not name or name in cases:
            print(f"line {line_number}: empty or duplicate case", file=sys.stderr)
            return 1
        cases.add(name)
        try:
            width = signed_decimal(width_text)
            height = signed_decimal(height_text)
            source_offset = unsigned_decimal(source_text)
            count_offset = unsigned_decimal(count_text)
            input_bytes = bytes.fromhex(input_hex)
            actual_bytes = bytes.fromhex(actual_hex)
        except ValueError as exc:
            print(f"{name}: invalid numeric or hex field: {exc}", file=sys.stderr)
            return 1
        if input_hex != input_hex.lower() or actual_hex != actual_hex.lower():
            print(f"{name}: capture hex is not canonical lowercase", file=sys.stderr)
            return 1
        if len(input_hex) != len(input_bytes) * 2 or len(actual_hex) != len(actual_bytes) * 2:
            print(f"{name}: capture hex length is not canonical", file=sys.stderr)
            return 1
        if len(input_bytes) != len(actual_bytes) or len(input_bytes) % 4 != 0:
            print(f"{name}: capture word length mismatch", file=sys.stderr)
            return 1
        words = len(input_bytes) // 4
        if words < 2 * GUARD_WORDS:
            print(f"{name}: too short for prefix and suffix guards", file=sys.stderr)
            return 1
        values = struct.unpack(f"<{words}I", input_bytes)
        actual = struct.unpack(f"<{words}I", actual_bytes)
        if any(word != GUARD for word in values[:GUARD_WORDS] + values[-GUARD_WORDS:]):
            print(f"{name}: malformed initial guard words", file=sys.stderr)
            return 1
        if any(word != GUARD for word in actual[:GUARD_WORDS] + actual[-GUARD_WORDS:]):
            print(f"{name}: native call touched guard words", file=sys.stderr)
            return 1

        expected = list(values)
        case_increments = 0
        case_wraps = 0
        case_max_row_nonzero = 0
        if width > 0 and height > 0:
            positive_cases += 1
            data_end = words - GUARD_WORDS
            total = width * height
            if (
                source_offset < GUARD_WORDS
                or count_offset < GUARD_WORDS
                or source_offset + total > data_end
                or count_offset + width > data_end
            ):
                print(f"{name}: positive call outside guarded data region", file=sys.stderr)
                return 1
            source_end = source_offset + total
            count_end = count_offset + width
            if max(source_offset, count_offset) < min(source_end, count_end):
                overlapping_cases += 1
            for row in range(height):
                nonzero_this_row = 0
                row_base = source_offset + row * width
                for column in range(width):
                    # Both loads and stores observe one shared workspace.  A
                    # previous count update can therefore change a later read.
                    if expected[row_base + column] != 0:
                        nonzero_this_row += 1
                        destination = count_offset + column
                        before = expected[destination]
                        if before == MASK:
                            case_wraps += 1
                        expected[destination] = (before + 1) & MASK
                        case_increments += 1
                case_max_row_nonzero = max(case_max_row_nonzero, nonzero_this_row)
        elif width == 0 or height == 0:
            zero_cases += 1
            if source_offset != GUARD_WORDS or count_offset != GUARD_WORDS:
                print(f"{name}: zero dimension offsets are not probes", file=sys.stderr)
                return 1
        else:
            negative_cases += 1
            if source_offset != GUARD_WORDS or count_offset != GUARD_WORDS:
                print(f"{name}: negative dimension offsets are not probes", file=sys.stderr)
                return 1

        if tuple(expected) != actual:
            mismatch = next(
                i for i, (a, b) in enumerate(zip(expected, actual)) if a != b
            )
            print(
                f"{name}: native mismatch at word {mismatch}: "
                f"expected {expected[mismatch]:08x}, actual {actual[mismatch]:08x}",
                file=sys.stderr,
            )
            return 1
        changed = sum(a != b for a, b in zip(values, expected))
        changed_words += changed
        increments += case_increments
        wraps += case_wraps
        max_row_nonzero = max(max_row_nonzero, case_max_row_nonzero)
        if width == 640 and height == 480:
            full_frame_width, full_frame_height = width, height
        total_words += words
        details.append(
            f"{name} {width}x{height} offsets={source_offset}/{count_offset} "
            f"words={words} changed={changed} increments={case_increments} wraps={case_wraps}"
        )
        output_lines.append(
            f"{name}\t{width}\t{height}\t{source_offset}\t{count_offset}"
            f"\t{input_hex}\t{actual_hex}"
        )

    if not cases:
        print("raw capture has no cases", file=sys.stderr)
        return 1
    if (full_frame_width, full_frame_height) != (640, 480):
        print("raw capture is missing the full frame case", file=sys.stderr)
        return 1
    output_bytes = ("\n".join(output_lines) + "\n").encode("ascii")
    output_path.write_bytes(output_bytes)
    print(
        f"native_rows={len(cases)} positive_cases={positive_cases} "
        f"zero_cases={zero_cases} negative_cases={negative_cases} "
        f"overlapping_cases={overlapping_cases} total_words_each={total_words} "
        f"changed_words={changed_words} increments={increments} wraps={wraps} "
        f"max_row_nonzero={max_row_nonzero} output_bytes={len(output_bytes)} "
        f"sha256={hashlib.sha256(output_bytes).hexdigest()}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
