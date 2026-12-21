#!/usr/bin/env python3
"""Read-only comparison of frozen independent and native raw scalar traces.

This diagnostic does not launch the native engine and does not feed its values
into any production measurement path.  It records a lead for upstream work,
not a native-compatibility result.
"""

from __future__ import annotations

import argparse
import csv
import hashlib
import json
import math
from pathlib import Path
import statistics
import struct


OWN = Path("analysis/native_grouped_scalars_r61/portable_offline_sxt.tsv")
NATIVE = Path("analysis/native_grouped_scalars_r61/native_values_group.tsv")


def f32_bits(value: float) -> int:
    return struct.unpack("<I", struct.pack("<f", value))[0]


def f32_from_bits(bits: int) -> float:
    return struct.unpack("<f", struct.pack("<I", bits))[0]


def correlation(left: list[float], right: list[float]) -> float:
    mx = sum(left) / len(left)
    my = sum(right) / len(right)
    denominator = math.sqrt(
        sum((x - mx) ** 2 for x in left) * sum((y - my) ** 2 for y in right)
    )
    return sum((x - mx) * (y - my) for x, y in zip(left, right)) / denominator


def own_positive(root: Path, field: str) -> list[tuple[float, float]]:
    with (root / OWN).open(encoding="utf-8", newline="") as handle:
        result = []
        for row in csv.DictReader(handle, delimiter="\t"):
            try:
                value = float(row[field])
                elapsed = float(row["time_s"])
            except ValueError:
                continue
            if math.isfinite(value) and value > 0 and math.isfinite(elapsed):
                result.append((elapsed, value))
        return result


def native_changes(root: Path, channel: int) -> list[tuple[float, int]]:
    result = []
    previous_bits = None
    with (root / NATIVE).open(encoding="utf-8", newline="") as handle:
        for row in csv.DictReader(handle, delimiter="\t"):
            if row["id"] != str(channel) or row["sub_id"] != "0":
                continue
            bits = int(row["bits"])
            value = f32_from_bits(bits)
            if (previous_bits is not None and bits != previous_bits
                    and math.isfinite(value) and value > 0):
                result.append((float(row["time"]), bits))
            previous_bits = bits
    return result


def inspect(root: Path, field: str, channel: int) -> dict:
    own = own_positive(root, field)
    native = native_changes(root, channel)
    # Native readouts trail the independent publication by about one frame.
    pairs = []
    for elapsed, bits in native:
        if elapsed < 3.0:
            continue
        own_time, own_value = min(own, key=lambda pair: abs(pair[0] - elapsed - 1.0 / 30.0))
        value = f32_from_bits(bits)
        pairs.append((elapsed, own_time, value, own_value))
    relative = [abs(o - n) / n for _, _, n, o in pairs]
    return {
        "independent_field": field,
        "native_direct_channel": channel,
        "independent_finite_positive_samples": len(own),
        "native_distinct_positive_changes": len(native),
        "post_transient_pairs": len(pairs),
        "alignment_note": "nearest independent time_s to native time + 1/30 s",
        "pearson": correlation([n for _, _, n, _ in pairs], [o for _, _, _, o in pairs]),
        "median_relative_error": statistics.median(relative),
        "shared_binary32_bit_patterns": len(
            {f32_bits(v) for _, v in own} & {b for _, b in native}
        ),
        "examples": [
            {"native_time": t, "independent_time_s": q, "native": n, "independent": o}
            for t, q, n, o in pairs[:4]
        ],
        "limit": "numeric proximity only; not an equality test or a recovered algorithm",
    }


def evaluate(root: Path) -> dict:
    return {
        "schema": "vibra.independent-period-correspondence-r94/v1",
        "diagnostic_only": True,
        "native_compatible": False,
        "acceptance_delta": {"native_xml_verified_routes": 0, "required_routes": 2},
        "source_sha256": {
            str(path): hashlib.sha256((root / path).read_bytes()).hexdigest()
            for path in (OWN, NATIVE)
        },
        "comparisons": [
            inspect(root, "f7", 192),
            inspect(root, "f8", 193),
        ],
        "not_established": [
            "identity of native channel and independent estimator",
            "causal reconstruction of native raw scalars",
            "production measurement XML or histogram parity",
        ],
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2])
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    result = evaluate(args.root)
    text = json.dumps(result, ensure_ascii=False, indent=2) + "\n"
    if args.output:
        args.output.write_text(text, encoding="utf-8")
    else:
        print(text, end="")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
