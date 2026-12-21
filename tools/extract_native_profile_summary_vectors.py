#!/usr/bin/env python3
"""Audit direct ViEngine 0x180387030 captures and freeze the supported domain.

This is a research/data tool, not part of the portable runtime. The independent
checks below describe the observed finite, non-overflowing input domain. They
do not claim native behaviour for NaN/Inf or overflowing float32 sums.
"""
import hashlib
import math
import struct
import sys
from pathlib import Path


def f32(value: float) -> float:
    return struct.unpack("<f", struct.pack("<f", value))[0]


def bits(value: float) -> str:
    return struct.pack(">f", value).hex()


def words(data: bytes) -> list[int]:
    return list(struct.unpack("<" + "I" * (len(data) // 4), data))


def signed32(value: int) -> int:
    value &= 0xFFFFFFFF
    return value - 0x100000000 if value >= 0x80000000 else value


def main() -> int:
    if len(sys.argv) != 3:
        print("usage: extract_native_profile_summary_vectors.py RAW_TSV OUTPUT_TSV")
        return 64
    source, target = map(Path, sys.argv[1:])
    raw = source.read_bytes()
    rows = raw.decode("ascii").splitlines()
    if len(rows) != 25 or len({row.split("\t")[0] for row in rows}) != 25:
        raise ValueError("expected 25 unique native capture rows")
    header = (
        "case\tcount\tbase\tinput_bits_hex\tinitial_hist_hex\t"
        "sum_bits\tmaximum_bits\tmaximum_index\tnonzero_count\toutput_hist_hex"
    )
    output = [header]
    changed_bins = 0
    wrapped_increments = 0
    for row in rows:
        columns = row.split("\t")
        if len(columns) != 10:
            raise ValueError("capture row does not have ten columns")
        name, count_text, base_text, values_hex, initial_hex, sum_hex, max_hex, index_text, nonzero_text, output_hex = columns
        count, base, max_index, nonzero_count = map(int, (count_text, base_text, index_text, nonzero_text))
        if count < 0 or not -(1 << 31) <= base <= (1 << 31) - 1:
            raise ValueError(f"{name}: argument outside captured domain")
        value_bytes = bytes.fromhex(values_hex)
        expected_values = 4 * (count if count else 1)
        if len(value_bytes) != expected_values or not (-(1 << 31) <= max_index <= (1 << 31) - 1):
            raise ValueError(f"{name}: bad values length or maximum index")
        initial_bytes, output_bytes = bytes.fromhex(initial_hex), bytes.fromhex(output_hex)
        if len(initial_bytes) != 1024 or len(output_bytes) != 1024:
            raise ValueError(f"{name}: histogram hex is not 256 words")
        initial, actual = words(initial_bytes), words(output_bytes)
        values = [f32(v) for v in struct.unpack("<" + "f" * (len(value_bytes) // 4), value_bytes)]
        if not all(math.isfinite(v) and math.isfinite(f32(v + 0.5)) for v in values):
            raise ValueError(f"{name}: capture is outside the finite shifted domain")
        maximum = values[0]
        selected_index = signed32(base)
        total = 0.0
        selected = 0
        expected_hist = initial.copy()
        for i, value in enumerate(values[:count]):
            shifted = f32(value + 0.5)
            truncated = math.trunc(shifted)
            if not -(1 << 31) <= truncated < (1 << 31):
                truncated = -(1 << 31)  # cvttss2si indefinite result
            if truncated != 0:
                total = f32(total + shifted)
                if not math.isfinite(total):
                    raise ValueError(f"{name}: cumulative sum overflowed")
                if shifted >= maximum:
                    maximum = shifted
                    selected_index = signed32(base + i)
                bin_index = min(255, truncated) if truncated >= 0 else 0
                if expected_hist[bin_index] == 0xFFFFFFFF:
                    wrapped_increments += 1
                expected_hist[bin_index] = (expected_hist[bin_index] + 1) & 0xFFFFFFFF
                selected += 1
        if actual != expected_hist:
            differing = [i for i in range(256) if actual[i] != expected_hist[i]]
            raise ValueError(f"{name}: histogram mismatch at {differing[:8]}")
        changed_bins += sum(a != b for a, b in zip(initial, actual))
        if bits(total) != sum_hex or bits(maximum) != max_hex or max_index != selected_index or nonzero_count != selected:
            raise ValueError(
                f"{name}: summary mismatch sum={bits(total)}/{sum_hex} "
                f"max={bits(maximum)}/{max_hex} index={selected_index}/{max_index} "
                f"count={selected}/{nonzero_count}"
            )
        output.append(row)
    frozen = ("\n".join(output) + "\n").encode("utf-8")
    target.write_bytes(frozen)
    print(
        f"rows={len(rows)} native_calls={len(rows)} histogram_words={len(rows) * 256} "
        f"changed_bins={changed_bins} wrapped_max_increments={wrapped_increments} "
        f"raw_sha256={hashlib.sha256(raw).hexdigest()} frozen_sha256={hashlib.sha256(frozen).hexdigest()}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
