#!/usr/bin/env python3
"""Read-only R47 audit of observed native M fields and portable F6 candidates.

This compares values already present in two retained fixtures.  It does not
run the vendor engine, generate an XML document, or implement a measurement
algorithm.  In particular, approximate printed-field identities are not
native generation formulas.
"""
from __future__ import annotations

import argparse
import collections
import csv
import hashlib
import json
import math
from pathlib import Path
import statistics
import struct
import xml.etree.ElementTree as ET

SCHEMA = "vibra.native-measurement-field-audit-r47/v1"
NATIVE_SHA256 = "25de871dd2735b512f2e26015b259e301e4ced6eca4196bdca1c3e7fc4cb003b"
FIXTURE_SHA256 = "867e5d990fd10028390b70ab7fb2fc9fa5e932cf27e60314677f6b8e3980577c"
FIELDS = ("M", "S", "Vi", "BMin", "CMin", "BMax", "CMax")


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def f32(value: float) -> float:
    return struct.unpack("<f", struct.pack("<f", value))[0]


def close(a: float, b: float, tolerance: float = 2e-5) -> bool:
    return abs(a - b) <= tolerance * max(1.0, abs(b))


def audit_native(data: bytes) -> tuple[dict, str]:
    digest = sha256(data)
    if digest != NATIVE_SHA256:
        raise ValueError("retained native M fixture digest changed")
    root = ET.fromstring(data)
    if root.tag != "stat":
        raise ValueError("native M fixture must have stat root")
    groups: dict[str, list[dict]] = {}
    checks: dict[str, object] = {}
    for group in ("M", "M1", "M2"):
        nodes = list(root.find(group))
        if len(nodes) != 50:
            raise ValueError(f"{group}: expected 50 observed items")
        rows = []
        for index, node in enumerate(nodes):
            values = {child.tag: child.text for child in node if child.text is not None}
            if not all(field in values for field in (*FIELDS, "id")):
                raise ValueError(f"{group}[{index}]: missing observed field")
            numbers = {field: float(values[field]) for field in FIELDS}
            if not all(math.isfinite(value) for value in numbers.values()):
                raise ValueError(f"{group}[{index}]: non-finite number")
            row = {"index": index, "id": values["id"], **numbers}
            rows.append(row)
        groups[group] = rows
        identifiers = [row["id"] for row in rows]
        duplicates = {key: count for key, count in collections.Counter(identifiers).items() if count > 1}
        if duplicates != {
            "VI_VAR_STAT_RES_F5X": 2,
            "VI_VAR_STAT_RES_F6": 2,
            "VI_VAR_STAT_RES_F9": 2,
        }:
            raise ValueError(f"{group}: duplicate identifier shape changed")
        nonzero = lambda field: [row for row in rows if row[field] != 0.0]
        checks[f"{group}_nonzero"] = {field: len(nonzero(field)) for field in ("M", "S", "Vi")}
        checks[f"{group}_duplicate_ids"] = duplicates
    expected_nonzero = {"M": [45, 42, 42], "S": [41, 41, 39], "Vi": [39, 39, 39]}
    for field, expected in expected_nonzero.items():
        counts = [checks[f"{group}_nonzero"][field] for group in ("M", "M1", "M2")]
        if counts != expected:
            raise ValueError(f"unexpected {field} nonzero count: {counts}")

    ratio_audit = {}
    for group, rows in groups.items():
        exact = 0
        approximate = 0
        zero = 0
        errors = []
        for row in rows:
            mean, sigma, variability = row["M"], row["S"], row["Vi"]
            if mean == 0.0 or sigma == 0.0:
                if variability != 0.0:
                    raise ValueError(f"{group}[{row['index']}]: nonzero Vi for zero M/S")
                zero += 1
                continue
            candidates = (f32(sigma / mean), f32(100.0 * sigma / mean))
            if variability in candidates:
                exact += 1
                continue
            candidate = min(candidates, key=lambda value: abs(value - variability))
            relative_error = abs(candidate - variability) / max(1e-300, abs(variability))
            errors.append(relative_error)
            if relative_error <= 2e-5:
                approximate += 1
        if zero != 11 or approximate + exact != 39:
            raise ValueError(f"{group}: unexpected Vi comparison coverage")
        ratio_audit[group] = {
            "M_or_S_zero": zero,
            "exact_either_binary32_candidates": exact,
            "within_relative_2e_5": approximate,
            "max_relative_error_within_2e_5": max(errors, default=0.0),
        }

    copied_rows = {}
    for group, rows in groups.items():
        for identifier in ("VI_VAR_STAT_RES_F5X", "VI_VAR_STAT_RES_F6", "VI_VAR_STAT_RES_F9"):
            pair = [row for row in rows if row["id"] == identifier]
            if len(pair) != 2:
                raise ValueError(f"{group} {identifier}: expected two observed rows")
            first, second = pair
            if first["index"] >= second["index"]:
                raise ValueError(f"{group} {identifier}: row order changed")
            if any(f32(second[field] * 100.0) != first[field] for field in FIELDS):
                raise ValueError(f"{group} {identifier}: x100 field relation not exact in binary32")
            copied_rows[f"{group}:{identifier}"] = {
                "percent_row_index": first["index"],
                "normalized_row_index": second["index"],
                "M_S_Vi_percent": [first["M"], first["S"], first["Vi"]],
                "M_S_Vi_normalized": [second["M"], second["S"], second["Vi"]],
                "all_seven_normalized_times_100_binary32_equal_percent": True,
            }
    return {"sha256": digest, "groups": groups, "checks": checks,
            "vi_approximation": ratio_audit, "duplicate_scale_pairs": copied_rows}, digest


def audit_fixture(data: bytes) -> dict:
    digest = sha256(data)
    if digest != FIXTURE_SHA256:
        raise ValueError("retained portable offline fixture digest changed")
    reader = csv.DictReader(data.decode("utf-8").splitlines(), delimiter="\t")
    if reader.fieldnames is None or not {"period_published", "f6", "f9"} <= set(reader.fieldnames):
        raise ValueError("portable fixture lacks expected measured columns")
    rows = list(reader)
    published = [row for row in rows if row["period_published"] == "1"]
    factors = {name: [f32(float(row[name])) for row in published] for name in ("f6", "f9")}
    if len(rows) != 1903 or len(published) != 422:
        raise ValueError("portable fixture row counts changed")
    summaries = {}
    for name, values in factors.items():
        mean = statistics.mean(values)
        sigma = statistics.stdev(values)
        summaries[name] = {
            "count": len(values), "minimum": min(values), "maximum": max(values),
            "sample_mean_binary32_inputs": mean, "sample_stdev_ddof1_binary32_inputs": sigma,
        }
    return {"sha256": digest, "rows": len(rows), "published_rows": len(published),
            "summaries": summaries}


def audit(native_data: bytes, fixture_data: bytes) -> dict:
    native, native_digest = audit_native(native_data)
    portable = audit_fixture(fixture_data)
    comparisons = []
    for group, rows in native["groups"].items():
        # The second occurrence is the normalized F6 row, not the percent copy.
        f6 = [row for row in rows if row["id"] == "VI_VAR_STAT_RES_F6"][1]
        own_mean = portable["summaries"]["f6"]["sample_mean_binary32_inputs"]
        own_sigma = portable["summaries"]["f6"]["sample_stdev_ddof1_binary32_inputs"]
        comparisons.append({
            "group": group, "native_row_index": f6["index"],
            "native_normalized_F6_M": f6["M"], "portable_published_F6_mean": own_mean,
            "relative_mean_difference": (own_mean - f6["M"]) / f6["M"],
            "native_normalized_F6_S": f6["S"], "portable_published_F6_stdev": own_sigma,
            "relative_stdev_difference": (own_sigma - f6["S"]) / f6["S"],
        })
    return {
        "schema": SCHEMA, "native": native, "portable": portable,
        "F6_comparison_is_descriptive_not_an_equality_test": comparisons,
        "limits": [
            "The retained native report is one Windows vendor-callback run; the portable offline table is another fixture and capture window.",
            "Different means do not prove the native upstream algorithm. They reject using this table directly as exact native F6 rows.",
            "Vi approximately tracks S/M with different displayed scales, but field-level agreement does not establish the hidden-precision formula.",
            "No M row generator or histH upstream connection is added by this audit."
        ],
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    root = Path(__file__).resolve().parents[2]
    parser.add_argument("--native", type=Path, default=root / "analysis/native_report_r41/native_M.xml")
    parser.add_argument("--fixture", type=Path, default=root / "analysis/workbench_measured_factors_r15/offline_sxt_metrics.tsv")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    result = audit(args.native.read_bytes(), args.fixture.read_bytes())
    encoded = (json.dumps(result, ensure_ascii=False, indent=2) + "\n").encode("utf-8")
    if args.output is not None:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_bytes(encoded)
    n = result["native"]
    print(f"OK {SCHEMA}: rows=150 groups=3 nonzero_M=129 scaled_pairs=9 "
          f"portable_published_F6={result['portable']['published_rows']} json_sha256={sha256(encoded)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
