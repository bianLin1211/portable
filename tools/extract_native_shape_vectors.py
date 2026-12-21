#!/usr/bin/env python3
"""Validate the direct ViEngine shape oracle and freeze its TSV with LF."""

from __future__ import annotations

import math
import struct
import sys
from pathlib import Path

HEADER = (
    "case\toperation\tmode\tflag\tcount\tinput_hex\toutput_hex\tguard_hex"
)
GUARD_WORDS = 8
GUARD_BYTES = struct.pack("<I", 0xA5A5A55A) * GUARD_WORDS
INT32_MIN = -(1 << 31)
INT32_MAX = (1 << 31) - 1


def signed32(bits: int) -> int:
    bits &= 0xFFFFFFFF
    return bits - (1 << 32) if bits >= (1 << 31) else bits


def packed(values: tuple[int, ...], count: int, what: str) -> bytes:
    if len(values) != count:
        raise ValueError(f"{what}: expected {count} int32 values, got {len(values)}")
    return struct.pack(f"<{count}i", *values)


def decoded_hex(text: str, expected_bytes: int, what: str) -> bytes:
    if len(text) != expected_bytes * 2 or text != text.lower():
        raise ValueError(f"{what}: invalid lowercase hex length")
    data = bytes.fromhex(text)
    if len(data) != expected_bytes:
        raise ValueError(f"{what}: decoded byte count")
    return data


def rounded(value: float) -> int:
    shifted = value + 0.5 if value >= 0.0 else value - 0.5
    if not (-2147483649.0 < shifted < 2147483648.0):
        return INT32_MIN
    return int(shifted)


def scalar_value(x: int, mode: int) -> int:
    if mode == 1:
        negated = signed32(-x)
        try:
            value = math.exp(float(negated) / 10.0) * 1000.0
        except OverflowError:
            value = math.inf
        return rounded(value)
    if mode == 2:
        scaled = float(x) / 10.0
        return rounded(math.exp(-(scaled * scaled)) * 1000.0)
    if mode == 3:
        return 1
    if mode == 4:
        return 1000 if signed32(abs(x)) == 25 else 0
    if mode == 5:
        magnitude = signed32(abs(x))
        if magnitude > 100:
            return 0
        return rounded(abs(math.sin(float(x) * math.pi / 100.0)) * 1000.0)
    return 0


def table_value(index: int, mode: int) -> int:
    # Table inputs are non-negative distances, so scalar_value's wrapped
    # negate/absolute operations reduce to the ordinary formulas here.
    if mode == 1:
        return rounded(math.exp(-float(index) / 10.0) * 1000.0)
    if mode == 2:
        scaled = float(index) / 10.0
        return rounded(math.exp(-(scaled * scaled)) * 1000.0)
    if mode == 3:
        return 1
    if mode == 4:
        return 1000 if index == 25 else 0
    if mode == 5:
        if index > 100:
            return 0
        return rounded(abs(math.sin(float(index) * math.pi / 100.0)) * 1000.0)
    return 0


def extract(raw: Path, destination: Path) -> str:
    data = raw.read_bytes()
    text = data.decode("ascii")
    lines = text.splitlines()
    if not lines or lines[0] != HEADER or len(lines) != 1047:
        raise ValueError("unexpected native shape TSV header or row count")
    seen: set[str] = set()
    output: list[str] = [HEADER]
    scalar_rows = table_rows = scalar_calls = table_calls = 0
    scalar_values = table_values = guard_words = 0
    for line_number, line in enumerate(lines[1:], 2):
        fields = line.split("\t")
        if len(fields) != 8:
            raise ValueError(f"line {line_number}: expected eight columns")
        name, operation, mode_text, flag_text, count_text, input_hex, output_hex, guard_hex = fields
        if not name or name in seen:
            raise ValueError(f"line {line_number}: duplicate or empty case")
        seen.add(name)
        mode = int(mode_text)
        count = int(count_text)
        if not INT32_MIN <= mode <= INT32_MAX or count < 0 or str(count) != count_text:
            raise ValueError(f"{name}: signed mode or non-negative decimal count")
        if operation == "scalar":
            if flag_text != "-" or guard_hex != "-" or count == 0:
                raise ValueError(f"{name}: scalar row contract")
            inputs = decoded_hex(input_hex, count * 4, name + " input")
            outputs = decoded_hex(output_hex, count * 4, name + " output")
            actual = struct.unpack(f"<{count}i", outputs)
            inputs_i = struct.unpack(f"<{count}i", inputs)
            for x, got in zip(inputs_i, actual):
                want = scalar_value(x, mode)
                if got != want:
                    raise ValueError(f"{name}: scalar mode={mode} x={x} native={got} algebra={want}")
            scalar_rows += 1
            scalar_calls += count
            scalar_values += count
        elif operation == "table":
            flag = int(flag_text)
            if not 0 <= flag <= 255 or str(flag) != flag_text or input_hex != "-":
                raise ValueError(f"{name}: table flag/input contract")
            outputs = decoded_hex(output_hex, count * 4, name + " output")
            guard = decoded_hex(guard_hex, GUARD_WORDS * 4, name + " guard")
            if guard != GUARD_BYTES:
                raise ValueError(f"{name}: guard sentinel changed")
            actual = struct.unpack(f"<{count}i", outputs)
            centered = flag != 0
            for i, got in enumerate(actual):
                index = abs(i - (count // 2)) if centered else i
                want = table_value(index, mode)
                if got != want:
                    raise ValueError(f"{name}: table mode={mode} flag={flag} i={i} native={got} algebra={want}")
            table_rows += 1
            table_calls += 1
            table_values += count
            guard_words += GUARD_WORDS
        else:
            raise ValueError(f"line {line_number}: unknown operation {operation}")
        output.append("\t".join(fields))
    if (scalar_rows, table_rows, scalar_calls, table_calls) != (18, 1028, 197988, 1028):
        raise ValueError("unexpected native scalar/table case totals")
    destination.write_bytes(("\n".join(output) + "\n").encode("ascii"))
    return (
        f"rows={scalar_rows + table_rows} scalar_rows={scalar_rows} table_rows={table_rows} "
        f"scalar_calls={scalar_calls} table_calls={table_calls} "
        f"scalar_values={scalar_values} table_values={table_values} "
        f"guard_words={guard_words} algebra_mismatches=0"
    )


def main() -> int:
    if len(sys.argv) != 3:
        print("usage: extract_native_shape_vectors.py RAW_TSV OUTPUT_TSV", file=sys.stderr)
        return 64
    try:
        summary = extract(Path(sys.argv[1]), Path(sys.argv[2]))
    except (OSError, ValueError, struct.error, OverflowError) as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 1
    print(summary)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
