#!/usr/bin/env python3
"""Compare frozen independent F1X samples with the native grouped F1X trace.

Read-only diagnostic; it neither launches native code nor feeds native values
into production. Matching binary32 patterns are evidence for an upstream lead,
not a replacement algorithm or a report acceptance result.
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


def bits(value: float) -> int:
    return struct.unpack("<I", struct.pack("<f", value))[0]


def value(code: int) -> float:
    return struct.unpack("<f", struct.pack("<I", code))[0]


def pearson(left: list[float], right: list[float]) -> float:
    mx, my = sum(left) / len(left), sum(right) / len(right)
    return sum((x - mx) * (y - my) for x, y in zip(left, right)) / math.sqrt(
        sum((x - mx) ** 2 for x in left) * sum((y - my) ** 2 for y in right)
    )


def evaluate(root: Path) -> dict:
    with (root / NATIVE).open(encoding="utf-8", newline="") as handle:
        native = []
        previous = None
        for row in csv.DictReader(handle, delimiter="\t"):
            if row["id"] != "10009" or row["sub_id"] != "183":
                continue
            code = int(row["bits"])
            number = value(code)
            if (previous is not None and code != previous
                    and math.isfinite(number) and number > 0):
                native.append((float(row["time"]), code))
            previous = code
    own = []
    with (root / OWN).open(encoding="utf-8", newline="") as handle:
        for row in csv.DictReader(handle, delimiter="\t"):
            try:
                number, elapsed = float(row["f1x_ratio"]), float(row["time_s"])
            except ValueError:
                continue
            if math.isfinite(number) and number > 0:
                own.append((elapsed, bits(number), number))
    own_codes = {code for _, code, _ in own}
    native_codes = {code for _, code in native}
    paired = []
    for elapsed, code in native:
        if elapsed < 1.0:
            continue
        q, own_code, own_value = min(
            own, key=lambda sample: abs(sample[0] - elapsed - 1.0 / 30.0)
        )
        paired.append((abs(own_code - code) == 0, abs(own_value - value(code)) / value(code),
                       elapsed, q, code, own_code))
    mismatches = [item for item in paired if not item[0]]
    nearby_exact = 0
    for elapsed, code in native:
        if elapsed >= 1.0 and any(
            q - elapsed >= 0.033332 and q - elapsed <= 0.033334 and own_code == code
            for q, own_code, _ in own
        ):
            nearby_exact += 1
    return {
        "schema": "vibra.independent-f1x-correspondence-r95/v1",
        "diagnostic_only": True,
        "native_compatible": False,
        "acceptance_delta": {"native_xml_verified_routes": 0, "required_routes": 2},
        "source_sha256": {
            str(path): hashlib.sha256((root / path).read_bytes()).hexdigest()
            for path in (OWN, NATIVE)
        },
        "independent_positive_samples": len(own),
        "native_positive_changes": len(native),
        "unique_binary32_patterns_in_common": len(own_codes & native_codes),
        "post_transient_native_events": len(paired),
        "aligned_pairs_exact": len(paired) - len(mismatches),
        "aligned_pairs_not_exact": len(mismatches),
        "nearby_exact_matches_at_about_one_frame": nearby_exact,
        "pearson_aligned_numeric": pearson(
            [value(n) for exact, rel, elapsed, q, n, o in paired],
            [value(o) for exact, rel, elapsed, q, n, o in paired],
        ),
        "mismatched_pair_relative_error": {
            "median": statistics.median(item[1] for item in mismatches),
            "minimum": min(item[1] for item in mismatches),
            "maximum": max(item[1] for item in mismatches),
        },
        "interpretation": [
            "The independent F1X output already reproduces a subset of native bit patterns.",
            "Most aligned samples still differ; neither the native estimator identity nor an equivalent implementation is established.",
            "No native value is consumed by production or used to generate a measurement report.",
        ],
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--root", type=Path, default=Path(__file__).resolve().parents[2])
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    text = json.dumps(evaluate(args.root), ensure_ascii=False, indent=2) + "\n"
    if args.output:
        args.output.write_text(text, encoding="utf-8")
    else:
        print(text, end="")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
