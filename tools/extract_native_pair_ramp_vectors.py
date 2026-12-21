#!/usr/bin/env python3
"""Independently replay the frozen native int32 pair-ramp table captures."""

from __future__ import annotations

import hashlib
import re
import struct
import sys
from pathlib import Path


HEADER = "case\tout_count\tvalue_count\tinput_hex\toutput_hex"
LOWER_HEX = re.compile(r"[0-9a-f]+")
INT32_MIN = -(1 << 31)
INT32_MAX = (1 << 31) - 1
MASK32 = 0xFFFFFFFF
GUARD = 0xA5A50000


def words(hex_text: str) -> list[int]:
    if hex_text == "-":
        return []
    if len(hex_text) % 8 or not LOWER_HEX.fullmatch(hex_text):
        raise AssertionError("expected lowercase whole-word little-endian hex")
    return [
        struct.unpack("<I", bytes.fromhex(hex_text)[offset : offset + 4])[0]
        for offset in range(0, len(bytes.fromhex(hex_text)), 4)
    ]


def signed(word: int) -> int:
    return word if word <= INT32_MAX else word - (1 << 32)


def native_words(n: int, m: int, inputs: list[int]) -> list[int]:
    """Model one memset and the observed nine-store overlapping segments."""

    need = 8 * (m - 1) + 1 if m > 1 else 0
    span = max(max(n, 0), need)
    memory = [GUARD | index for index in range(span)]
    if n > 0:
        memory[:n] = [MASK32] * n
    if n > 0 and m > 1:
        for i in range(1, m):
            a, b = signed(inputs[i - 1]), signed(inputs[i])
            if a < 0 or b < 0:
                continue
            start = 8 * (i - 1)
            if start >= n:
                continue
            for j in range(9):
                if start + j >= n:
                    break
                value = ((8 - j) * a + j * b + 4) & MASK32
                memory[start + j] = value
    return memory


def main() -> int:
    if len(sys.argv) != 3:
        print(f"usage: {Path(sys.argv[0]).name} native_raw.tsv frozen_vectors.tsv")
        return 64
    source = Path(sys.argv[1]).read_bytes()
    text = source.decode("ascii", errors="strict").replace("\r\n", "\n")
    if not text.endswith("\n"):
        raise AssertionError("native capture must end in a newline")
    lines = text.split("\n")[:-1]
    if not lines or lines[0] != HEADER:
        raise AssertionError("unexpected capture header")

    names: set[str] = set()
    output_lines = [HEADER]
    rows = 0
    calls_with_output = 0
    calls_with_observed_output = 0
    input_words = 0
    observed_words = 0
    changed_words = 0
    interpolation_writes = 0
    changed_by_interpolation = 0
    partial_segment_cases = 0
    negative_output_words = 0
    initialized_words = 0
    positive_calls = 0
    skipped_pairs = 0
    for line in lines[1:]:
        fields = line.split("\t")
        if len(fields) != 5:
            raise AssertionError(f"row {rows}: expected five columns")
        name, n_text, m_text, input_hex, output_hex = fields
        if not name or name in names:
            raise AssertionError(f"row {rows}: missing or duplicate case name")
        names.add(name)
        n, m = int(n_text), int(m_text)
        if not (INT32_MIN <= n <= INT32_MAX and INT32_MIN <= m <= INT32_MAX):
            raise AssertionError(f"{name}: signed int32 count out of range")
        if str(n) != n_text or str(m) != m_text:
            raise AssertionError(f"{name}: noncanonical integer spelling")
        inputs = words(input_hex)
        if inputs and len(inputs) != max(m, 0):
            raise AssertionError(f"{name}: input word count does not match value_count")
        if not inputs and m > 1:
            raise AssertionError(f"{name}: a positive multi-value table needs its input words")
        need = 8 * (m - 1) + 1 if m > 1 else 0
        span = max(max(n, 0), need)
        expected = native_words(n, m, inputs)
        if output_hex == "-":
            if span != 0 and n > 0:
                raise AssertionError(f"{name}: missing observed output")
            observed = []
        else:
            observed = words(output_hex)
            if len(observed) != span:
                raise AssertionError(f"{name}: observed span mismatch")
            calls_with_observed_output += 1
        if output_hex != "-" and observed != expected:
            for index, (want, got) in enumerate(zip(expected, observed)):
                if want != got:
                    raise AssertionError(
                        f"{name}: output mismatch at {index}: expected {want:08x}, got {got:08x}"
                    )
            raise AssertionError(f"{name}: output length mismatch")
        rows += 1
        input_words += len(inputs)
        observed_words += span
        changed_words += sum(want != (GUARD | i) for i, want in enumerate(expected))
        initialized_words += max(n, 0)
        if n > 0:
            positive_calls += 1
        if n > 0 and m > 1 and n < need:
            partial_segment_cases += 1
        if output_hex != "-":
            calls_with_output += 1
            negative_output_words += sum(w > INT32_MAX for w in observed)
        output_lines.append(line)

    # Recompute write outcome counts by tracking changed values as each store occurs.
    for line in lines[1:]:
        name, n_text, m_text, input_hex, output_hex = line.split("\t")
        n, m, inputs = int(n_text), int(m_text), words(input_hex)
        if n <= 0 or m <= 1:
            continue
        span = max(n, 8 * (m - 1) + 1)
        memory = [GUARD | index for index in range(span)]
        memory[:n] = [MASK32] * n
        for i in range(1, m):
            a, b = signed(inputs[i - 1]), signed(inputs[i])
            start = 8 * (i - 1)
            if a < 0 or b < 0 or start >= n:
                skipped_pairs += 1
                continue
            for j in range(9):
                if start + j >= n:
                    break
                value = ((8 - j) * a + j * b + 4) & MASK32
                interpolation_writes += 1
                if memory[start + j] != value:
                    changed_by_interpolation += 1
                memory[start + j] = value

    frozen = ("\n".join(output_lines) + "\n").encode("ascii")
    digest = hashlib.sha256(frozen).hexdigest()
    Path(sys.argv[2]).write_bytes(frozen)
    print(
        f"native_rows={rows} input_words={input_words} observed_span_words={observed_words} "
        f"changed_words={changed_words} initialized_words={initialized_words} "
        f"positive_calls={positive_calls} observed_output_calls={calls_with_observed_output} "
        f"interpolation_stores={interpolation_writes} "
        f"changed_by_interpolation={changed_by_interpolation} skipped_pairs={skipped_pairs} "
        f"partial_segment_cases={partial_segment_cases} negative_output_words={negative_output_words} "
        f"bytes={len(frozen)} sha256={digest}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
