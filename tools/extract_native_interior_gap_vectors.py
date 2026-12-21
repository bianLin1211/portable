#!/usr/bin/env python3
"""Independently replay and freeze native 0x180386c50 interior-gap captures."""
import argparse
import hashlib
import re
import struct
import sys
from pathlib import Path

GUARD = 0xA5A5A55A
GUARDS = 16
MASK = 0xFFFFFFFF
HEADER = "case\ta_offset_words\tb_offset_words\tcount\tunused_r9\tinput_hex\toutput_hex"


def parse_words(text: str) -> list[int]:
    if not text or len(text) % 8 or not re.fullmatch(r"[0-9a-f]+", text):
        raise ValueError("workspace is not nonempty lowercase little-endian word hex")
    return list(struct.unpack("<" + "I" * (len(text) // 8), bytes.fromhex(text)))


def as_s32(word: int) -> int:
    return word - 0x100000000 if word & 0x80000000 else word


def trunc_div(numerator: int, denominator: int) -> int:
    assert denominator > 0
    q = abs(numerator) // denominator
    return -q if numerator < 0 else q


def replay(original: list[int], a_off: int, b_off: int, count: int, stats: dict) -> list[int]:
    if a_off < 0 or b_off < 0:
        if a_off != -1 or b_off != -1 or count > 0:
            raise ValueError("only both-null nonpositive calls are representable in this capture")
        return original.copy()
    if a_off < GUARDS or b_off < GUARDS or a_off >= len(original) - GUARDS or b_off >= len(original) - GUARDS:
        raise ValueError("nonnull pointer offset outside guarded workspace")
    if count <= 0:
        return original.copy()
    if a_off + count > len(original) - GUARDS or b_off + count > len(original) - GUARDS:
        raise ValueError("positive-count array extends outside guarded workspace")
    if a_off != b_off:
        a_end, b_end = a_off + count, b_off + count
        if not (a_end <= b_off or b_end <= a_off):
            raise ValueError("capture has unsupported partial overlap")
    buf = original.copy()

    def find_anchor(offset: int) -> tuple[int, int]:
        for index in range(count - 1, -1, -1):
            word = buf[offset + index]
            if not (word & 0x80000000):
                return index, word
        return 0, -1

    a, va = find_anchor(a_off)
    b, vb = find_anchor(b_off)

    # The native routine fills negative runs from the right before any return.
    for offset, anchor in ((a_off, a), (b_off, b)):
        for index in range(anchor - 1, -1, -1):
            if buf[offset + index] & 0x80000000:
                new_word = buf[offset + index + 1]
                if new_word != buf[offset + index]:
                    stats["prefix_changed_words"] += 1
                buf[offset + index] = new_word

    if a == b or va < 0 or vb < 0:
        return buf
    stats["interpolated_cases"] += 1
    low, high = min(a, b), max(a, b)
    span = high - low
    half = span // 2
    for column in range(low, high + 1):
        product_a = abs(column - b) * va
        product_b = abs(column - a) * vb
        stats["product_wraps"] += int(product_a > MASK) + int(product_b > MASK)
        total = product_a + product_b + half
        stats["sum_wraps"] += int(total > MASK)
        numerator = as_s32(total & MASK)
        quotient = trunc_div(numerator, span)
        stats["negative_quotients"] += int(quotient < 0)
        word = quotient & MASK
        for offset, anchor in ((a_off, a), (b_off, b)):
            if column > anchor:
                stats["interpolation_writes"] += 1
                if buf[offset + column] != word:
                    stats["interpolation_changed_words"] += 1
                buf[offset + column] = word
    return buf


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("raw", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    data = args.raw.read_bytes()
    try:
        text = data.decode("ascii")
    except UnicodeDecodeError as error:
        raise ValueError("raw capture is not ASCII") from error
    lines = text.splitlines()
    if not lines or lines[0] != HEADER:
        raise ValueError("unexpected seven-column header")
    names: set[str] = set()
    stats = {key: 0 for key in (
        "positive_cases", "nonpositive_cases", "null_cases", "nonnull_cases",
        "alias_cases", "workspace_words_checked", "changed_words",
        "workspace_guard_words_checked", "prefix_changed_words",
        "interpolated_cases", "interpolation_writes",
        "interpolation_changed_words", "product_wraps", "sum_wraps",
        "negative_quotients",
    )}
    stats["maximum_count"] = 0
    r9_values: set[int] = set()
    max_words = 0
    output_lines = [HEADER]
    for line_number, line in enumerate(lines[1:], 2):
        fields = line.split("\t")
        if len(fields) != 7:
            raise ValueError(f"line {line_number}: expected seven fields")
        name, a_text, b_text, count_text, unused_text, before_hex, after_hex = fields
        if not re.fullmatch(r"[a-z0-9_]+", name) or name in names:
            raise ValueError(f"line {line_number}: invalid or duplicate name {name!r}")
        names.add(name)
        a_off, b_off, count, unused = (int(x, 10) for x in (a_text, b_text, count_text, unused_text))
        for value in (a_off, b_off, count, unused):
            if not -2147483648 <= value <= 2147483647:
                raise ValueError(f"line {line_number}: signed int32 outside range")
        original, observed = parse_words(before_hex), parse_words(after_hex)
        if len(original) != len(observed) or len(original) < 2 * GUARDS:
            raise ValueError(f"line {line_number}: inconsistent workspace dimensions")
        if any(w != GUARD for w in original[:GUARDS] + original[-GUARDS:]):
            raise ValueError(f"line {line_number}: input workspace guard mismatch")
        if any(w != GUARD for w in observed[:GUARDS] + observed[-GUARDS:]):
            raise ValueError(f"line {line_number}: native changed protected workspace guard")
        stats["workspace_words_checked"] += len(original)
        max_words = max(max_words, len(original))
        stats["workspace_guard_words_checked"] += 2 * GUARDS
        stats["null_cases" if a_off == -1 else "nonnull_cases"] += 1
        if count > 0:
            stats["positive_cases"] += 1
            stats["maximum_count"] = max(stats["maximum_count"], count)
            stats["alias_cases"] += int(a_off == b_off)
        else:
            stats["nonpositive_cases"] += 1
        r9_values.add(unused)
        expected = replay(original, a_off, b_off, count, stats)
        if expected != observed:
            mismatch = next(i for i, (x, y) in enumerate(zip(expected, observed)) if x != y)
            raise ValueError(f"line {line_number} {name}: independent mismatch at workspace word {mismatch}: expected {expected[mismatch]:08x}, native {observed[mismatch]:08x}")
        stats["changed_words"] += sum(x != y for x, y in zip(original, observed))
        output_lines.append(line)
    if not names:
        raise ValueError("capture has no cases")
    canonical = ("\n".join(output_lines) + "\n").encode("utf-8")
    args.output.write_bytes(canonical)
    print(f"native_rows={len(names)} positive_cases={stats['positive_cases']} "
          f"nonpositive_cases={stats['nonpositive_cases']} null_calls={stats['null_cases']} "
          f"nonnull_calls={stats['nonnull_cases']} alias_cases={stats['alias_cases']}")
    print(f"workspace_words_checked={stats['workspace_words_checked']} max_workspace_words={max_words} "
          f"changed_words={stats['changed_words']} guard_words_checked={stats['workspace_guard_words_checked']}")
    print(f"prefix_changed_words={stats['prefix_changed_words']} interpolated_cases={stats['interpolated_cases']} "
          f"interpolation_writes={stats['interpolation_writes']} "
          f"interpolation_changed_words={stats['interpolation_changed_words']}")
    print(f"product_wraps={stats['product_wraps']} sum_wraps={stats['sum_wraps']} "
          f"negative_quotients={stats['negative_quotients']} maximum_count={stats['maximum_count']} "
          f"distinct_unused_r9={len(r9_values)} independent_mismatches=0")
    print(f"bytes={len(canonical)} sha256={hashlib.sha256(canonical).hexdigest()}")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except ValueError as error:
        print(f"ERROR: {error}", file=sys.stderr)
        sys.exit(1)
