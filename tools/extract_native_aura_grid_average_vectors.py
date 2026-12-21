#!/usr/bin/env python3
"""Validate and freeze direct captures of ViEngine.dll RVA 0x354860.

The expected grid is recomputed in Python from uint16 rectangle sums and
integer arithmetic.  This script never loads the vendor DLL.
"""

from __future__ import annotations

import hashlib
import re
import struct
import sys
from pathlib import Path


ROWS = 48
COLUMNS = 60
GRID_WORDS = ROWS * COLUMNS
UINT32_MASK = 0xFFFFFFFF
MAX_CELL_AREA = 65537
EDGE_UINT32 = 0x7FFFFFFF


def main() -> int:
    if len(sys.argv) != 3:
        print(
            "usage: extract_native_aura_grid_average_vectors.py RAW_TSV OUT_TSV",
            file=sys.stderr,
        )
        return 64
    raw_path, output_path = map(Path, sys.argv[1:])
    try:
        text = raw_path.read_bytes().decode("ascii")
    except UnicodeDecodeError as exc:
        print(f"raw capture is not ASCII: {exc}", file=sys.stderr)
        return 1
    lines = text.splitlines()
    expected_header = "case\twidth\theight\tinput_hex\toutput_hex"
    if not lines or lines[0] != expected_header:
        print("missing or invalid raw capture header", file=sys.stderr)
        return 1
    names: set[str] = set()
    frozen = [expected_header]
    details: list[str] = []
    total_input_words = 0
    total_output_words = 0
    total_zero_area_cells = 0
    total_multiply_wraps = 0
    total_nonzero_values = 0
    widths: set[int] = set()
    heights: set[int] = set()
    maximum_cell_area = 0
    maximum_raw_sum = 0
    for line_number, line in enumerate(lines[1:], 2):
        fields = line.split("\t")
        if len(fields) != 5:
            print(f"line {line_number}: expected five fields", file=sys.stderr)
            return 1
        name, width_text, height_text, input_hex, actual_hex = fields
        if not name or name in names:
            print(f"line {line_number}: empty or duplicate case name", file=sys.stderr)
            return 1
        if not name.isascii() or not name.replace("_", "").isalnum():
            print(f"{name}: unexpected case name", file=sys.stderr)
            return 1
        names.add(name)
        if not re.fullmatch(r"[1-9][0-9]*", width_text) or not re.fullmatch(
            r"[1-9][0-9]*", height_text
        ):
            print(f"{name}: width and height must be canonical positive integers", file=sys.stderr)
            return 1
        width, height = int(width_text), int(height_text)
        pixels = width * height
        if pixels > EDGE_UINT32:
            print(f"{name}: input geometry outside the supported signed index domain", file=sys.stderr)
            return 1
        for hex_text, label in ((input_hex, "input"), (actual_hex, "output")):
            if not re.fullmatch(r"[0-9a-f]+", hex_text) or len(hex_text) % 2:
                print(f"{name}: {label} is not canonical lowercase hex", file=sys.stderr)
                return 1
        input_bytes = bytes.fromhex(input_hex)
        actual_bytes = bytes.fromhex(actual_hex)
        if len(input_bytes) != pixels * 2:
            print(f"{name}: input byte length mismatch", file=sys.stderr)
            return 1
        if len(actual_bytes) != GRID_WORDS * 4:
            print(f"{name}: output byte length mismatch", file=sys.stderr)
            return 1
        input_words = struct.unpack(f"<{pixels}H", input_bytes)
        actual = struct.unpack(f"<{GRID_WORDS}I", actual_bytes)
        expected: list[int] = []
        zero_area_cells = 0
        multiply_wraps = 0
        case_maximum_area = 0
        case_maximum_sum = 0
        for grid_row in range(ROWS):
            row_begin = grid_row * height // ROWS
            row_end = (grid_row + 1) * height // ROWS
            for grid_column in range(COLUMNS):
                column_begin = grid_column * width // COLUMNS
                column_end = (grid_column + 1) * width // COLUMNS
                area = (row_end - row_begin) * (column_end - column_begin)
                case_maximum_area = max(case_maximum_area, area)
                if area == 0:
                    value = 0
                    zero_area_cells += 1
                else:
                    if area > MAX_CELL_AREA:
                        print(f"{name}: cell area {area} exceeds the supported bound", file=sys.stderr)
                        return 1
                    raw_sum = 0
                    for image_row in range(row_begin, row_end):
                        offset = image_row * width + column_begin
                        raw_sum += sum(input_words[offset : offset + column_end - column_begin])
                    case_maximum_sum = max(case_maximum_sum, raw_sum)
                    if raw_sum > UINT32_MASK:
                        print(f"{name}: accumulator wrap outside the supported domain", file=sys.stderr)
                        return 1
                    numerator = raw_sum * 255
                    if numerator > UINT32_MASK:
                        multiply_wraps += 1
                    numerator &= UINT32_MASK
                    value = numerator // area
                expected.append(value)
        if tuple(expected) != actual:
            mismatch = next(i for i, (a, b) in enumerate(zip(expected, actual)) if a != b)
            print(
                f"{name}: mismatch at output word {mismatch}: "
                f"expected {expected[mismatch]}, actual {actual[mismatch]}",
                file=sys.stderr,
            )
            return 1
        widths.add(width)
        heights.add(height)
        total_input_words += pixels
        total_output_words += GRID_WORDS
        total_zero_area_cells += zero_area_cells
        total_multiply_wraps += multiply_wraps
        total_nonzero_values += sum(value != 0 for value in actual)
        maximum_cell_area = max(maximum_cell_area, case_maximum_area)
        maximum_raw_sum = max(maximum_raw_sum, case_maximum_sum)
        details.append(
            f"{name} {width}x{height} pixels={pixels} zero_area_cells={zero_area_cells} "
            f"multiply_wraps={multiply_wraps} max_cell_area={case_maximum_area} "
            f"max_raw_sum={case_maximum_sum} nonzero_outputs={sum(value != 0 for value in actual)}"
        )
        frozen.append("\t".join(fields))
    if len(names) != 20:
        print(f"expected 20 native cases, found {len(names)}", file=sys.stderr)
        return 1
    output_bytes = ("\n".join(frozen) + "\n").encode("ascii")
    output_path.write_bytes(output_bytes)
    print(
        f"native_rows={len(names)} frozen_bytes={len(output_bytes)} "
        f"sha256={hashlib.sha256(output_bytes).hexdigest()}"
    )
    print(
        f"distinct_widths={len(widths)} distinct_heights={len(heights)} "
        f"input_words={total_input_words} checked_output_words={total_output_words} "
        f"zero_area_cells={total_zero_area_cells} numerator_multiply_wraps={total_multiply_wraps} "
        f"nonzero_output_words={total_nonzero_values} maximum_cell_area={maximum_cell_area} "
        f"maximum_raw_cell_sum={maximum_raw_sum}"
    )
    print("\n".join(details))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
