#!/usr/bin/env python3
"""Independently replay the captured in-place centered int32 window means."""

from __future__ import annotations

import hashlib
import re
import struct
import sys
from pathlib import Path


HEADER = "case\tcount\tpointer\tinput_hex\toutput_hex\tprefix_guard_hex\tsuffix_guard_hex"
MASK32 = 0xFFFFFFFF
INT32_MAX = (1 << 31) - 1
GUARD = 0xA5A5A55A
LOWER_HEX = re.compile(r"[0-9a-f]+")
DECIMAL = re.compile(r"[0-9]+")


def words(hex_text: str) -> list[int]:
    if hex_text == "-":
        return []
    if len(hex_text) % 8 or not LOWER_HEX.fullmatch(hex_text):
        raise AssertionError("expected lowercase whole-word little-endian hex")
    raw = bytes.fromhex(hex_text)
    return list(struct.unpack(f"<{len(raw) // 4}I", raw))


def signed(word: int) -> int:
    return word if word <= INT32_MAX else word - (1 << 32)


def replay(inputs: list[int]) -> tuple[list[int], dict[str, int]]:
    """Use a fresh seven-element window for every output, not a running sum."""
    outputs: list[int] = []
    stats = {"wrapped_additions": 0, "negative_sum_windows": 0,
             "no_nonnegative_windows": 0, "negative_mean_words": 0}
    for center in range(len(inputs)):
        low = max(0, center - 3)
        high = min(len(inputs) - 1, center + 3)
        total = 0
        valid = 0
        for index in range(low, high + 1):
            value = signed(inputs[index])
            if value < 0:
                continue
            if total + value > MASK32:
                stats["wrapped_additions"] += 1
            total = (total + value) & MASK32
            valid += 1
        if valid == 0:
            result = -1
            stats["no_nonnegative_windows"] += 1
        else:
            mean = signed(total)
            if mean < 0:
                stats["negative_sum_windows"] += 1
            magnitude = abs(mean) // valid
            result = -magnitude if mean < 0 else magnitude
        if result < 0:
            stats["negative_mean_words"] += 1
        outputs.append(result & MASK32)
    return outputs, stats


def main() -> int:
    if len(sys.argv) != 3:
        print(f"usage: {Path(sys.argv[0]).name} native_raw.tsv frozen_vectors.tsv")
        return 64
    source = Path(sys.argv[1]).read_bytes()
    text = source.decode("ascii", errors="strict").replace("\r\n", "\n")
    if not text.endswith("\n"):
        raise AssertionError("native capture must end in newline")
    lines = text.split("\n")[:-1]
    if not lines or lines[0] != HEADER:
        raise AssertionError("unexpected capture header")

    names: set[str] = set()
    rows = 0
    null_calls = 0
    empty_guarded_calls = 0
    positive_calls = 0
    total_words = 0
    changed_words = 0
    guard_words = 0
    full_frame_words = 0
    diagnostics = {"wrapped_additions": 0, "negative_sum_windows": 0,
                   "no_nonnegative_windows": 0, "negative_mean_words": 0}

    for line in lines[1:]:
        columns = line.split("\t")
        if len(columns) != 7:
            raise AssertionError("expected seven TSV columns")
        name, count_text, pointer, input_hex, output_hex, prefix_hex, suffix_hex = columns
        if not name or name in names:
            raise AssertionError("missing or duplicate case name")
        names.add(name)
        if not DECIMAL.fullmatch(count_text):
            raise AssertionError("count must be unsigned decimal")
        count = int(count_text)
        if count > INT32_MAX:
            raise AssertionError("count outside int32 range")
        inputs = words(input_hex)
        observed = words(output_hex)
        prefix = words(prefix_hex)
        suffix = words(suffix_hex)
        expected_guards = [GUARD] * 8
        if prefix != expected_guards or suffix != expected_guards:
            raise AssertionError("native guard words changed")
        if len(inputs) != count or len(observed) != count:
            raise AssertionError("payload length differs from count")
        if pointer == "null":
            if count != 0:
                raise AssertionError("only the captured null zero-count call is accepted")
            null_calls += 1
        elif pointer == "guarded":
            if count == 0:
                empty_guarded_calls += 1
        else:
            raise AssertionError("unknown pointer mode")
        expected, replay_stats = replay(inputs)
        if observed != expected:
            index = next(i for i, (a, b) in enumerate(zip(observed, expected)) if a != b)
            raise AssertionError(
                f"independent mismatch {name} index={index} "
                f"native={observed[index]:08x} expected={expected[index]:08x}"
            )
        rows += 1
        if count > 0:
            positive_calls += 1
        total_words += count
        changed_words += sum(a != b for a, b in zip(inputs, observed))
        guard_words += len(prefix) + len(suffix)
        if name == "full_frame_nonnegative_heavy_307200":
            if count != 640 * 480:
                raise AssertionError("full frame is not 640x480 words")
            full_frame_words += count
        for key in diagnostics:
            diagnostics[key] += replay_stats[key]

    if full_frame_words != 307200:
        raise AssertionError("missing full-frame case")
    canonical = text.encode("ascii")
    Path(sys.argv[2]).write_bytes(canonical)
    print(
        f"native_rows={rows} null_calls={null_calls} "
        f"empty_guarded_calls={empty_guarded_calls} positive_calls={positive_calls} "
        f"words_checked={total_words} changed_words={changed_words} "
        f"guard_words_checked={guard_words} full_frame_words={full_frame_words} "
        f"wrapped_additions={diagnostics['wrapped_additions']} "
        f"negative_sum_windows={diagnostics['negative_sum_windows']} "
        f"no_nonnegative_windows={diagnostics['no_nonnegative_windows']} "
        f"negative_mean_words={diagnostics['negative_mean_words']} "
        f"independent_mismatches=0 bytes={len(canonical)} "
        f"sha256={hashlib.sha256(canonical).hexdigest()}"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main())
