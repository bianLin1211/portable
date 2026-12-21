#!/usr/bin/env python3
"""Inventory the stat rows of captured VibraImage report ``M`` XML files.

This is a read-only, standard-library evidence tool for the vendor report
layer.  It reads the three serialized stat sections M/M1/M2, checks their row
layout, and measures a small set of output-level numerical relations.  It is
not a report renderer and does not establish units or the internal algorithms
of the periodic statistics.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import struct
import sys
import tempfile
import xml.etree.ElementTree as ET


SCHEMA = "vibra.vendor-report-row-inventory/v1"
SECTION_TAGS = ("M", "M1", "M2")
FIELD_TAGS = ("title", "M", "S", "Vi", "BMin", "CMin", "BMax", "CMax", "id")
NUMERIC_FIELDS = ("M", "S", "Vi", "BMin", "CMin", "BMax", "CMax")
MIRROR_FIELDS = ("M", "S", "Vi", "BMin", "CMin", "BMax", "CMax")
RAW_FIRST = 18
RAW_LAST = 46
PERCENT_ORDINALS = tuple(range(3, 13)) + (47, 48)
MIRRORS = ((5, 30, "VI_VAR_STAT_RES_F5X"),
           (11, 32, "VI_VAR_STAT_RES_F6"),
           (12, 35, "VI_VAR_STAT_RES_F9"))

# The order and labels are facts from the fixed original report rows.  Titles
# are kept verbatim, including their spacing and punctuation.
VENDOR_METRICS = (
    ("VI_VAR_FPSIN", "每秒输入帧率"),
    ("VI_VAR_FPSOUTF", "每秒输出帧率"),
    ("VI_VAR_FPSOUTR", "实际每秒输出帧率"),
    ("VI_VAR_STAT_RES_P7", "攻击性(P7)"),
    ("VI_VAR_STAT_RES_P6", "压力(P6)"),
    ("VI_VAR_STAT_RES_F5X", "紧张/焦虑 (F5X)"),
    ("VI_VAR_STAT_RES_P19", "可疑(P19)"),
    ("VI_VAR_STAT_RES_P16", "平衡(P16)"),
    ("VI_VAR_STAT_RES_P17", "魅力(P17)"),
    ("VI_VAR_STAT_RES_P8", "活力(P8)"),
    ("VI_VAR_STAT_RES_P18", "自我调节(P18)"),
    ("VI_VAR_STAT_RES_F6", "抑郁(F6)"),
    ("VI_VAR_STAT_RES_F9", "神经质或情绪不稳定(F9)"),
    ("VI_VAR_STAT_RES_P21", "健康 (P21)"),
    ("VI_VAR_STAT_RES_P22", "健康? (P22)"),
    ("VI_VAR_STAT_RES_P23", "ΣVi (P23)"),
    ("VI_VAR_STAT_RES_P26", "外向性(P26)"),
    ("VI_VAR_STAT_RES_P27", "稳定性(P27)"),
    ("VI_VAR_STAT_RES_A1X", "A1 (fast)"),
    ("VI_VAR_STAT_RES_A1", "A1"),
    ("VI_VAR_STAT_RES_A2", "A2"),
    ("VI_VAR_STAT_RES_A3", "A3"),
    ("VI_VAR_STAT_RES_A4X", "A4 (fast)"),
    ("VI_VAR_STAT_RES_A4", "A4"),
    ("VI_VAR_STAT_RES_F1X", "F1 (快速)"),
    ("VI_VAR_STAT_RES_F1D", "dF1 (fast)"),
    ("VI_VAR_STAT_RES_F1", "F1"),
    ("VI_VAR_STAT_RES_F2", "F2"),
    ("VI_VAR_STAT_RES_F3", "F3"),
    ("VI_VAR_STAT_RES_F4", "F4"),
    ("VI_VAR_STAT_RES_F5X", "F5 (fast)"),
    ("VI_VAR_STAT_RES_F5", "F5"),
    ("VI_VAR_STAT_RES_F6", "F6"),
    ("VI_VAR_STAT_RES_F7", "F7"),
    ("VI_VAR_STAT_RES_F8", "F8"),
    ("VI_VAR_STAT_RES_F9", "F9"),
    ("VI_VAR_STAT_RES_S1", "S1"),
    ("VI_VAR_STAT_RES_S2", "S2"),
    ("VI_VAR_STAT_RES_S3", "S3"),
    ("VI_VAR_STAT_RES_S4", "S4"),
    ("VI_VAR_STAT_RES_S5", "S5"),
    ("VI_VAR_STAT_RES_S6", "S6"),
    ("VI_VAR_STAT_RES_S7", "S7"),
    ("VI_VAR_STAT_RES_P1", "P1"),
    ("VI_VAR_STAT_RES_P2", "P2"),
    ("VI_VAR_STAT_RES_P3", "P3"),
    ("VI_VAR_STAT_RES_P4", "P4"),
    ("VI_VAR_STAT_RES_P29", "P29(DP)"),
    ("VI_VAR_STAT_RES_P30", "p30(HP)"),
    ("VI_VAR_STAT_RES_P36", "AI(P36)"),
)


class InventoryError(ValueError):
    """The input does not have the expected report-row structure."""


def binary32(value: float) -> float:
    try:
        return struct.unpack("<f", struct.pack("<f", value))[0]
    except (OverflowError, struct.error) as exc:
        raise InventoryError(f"{value!r} is not representable as binary32") from exc


def binary32_bits(value: float) -> int:
    return struct.unpack("<I", struct.pack("<f", value))[0]


def ordered_bits(value: float) -> int:
    bits = binary32_bits(value)
    return (bits ^ 0xFFFFFFFF) if bits >> 31 else (bits | 0x80000000)


def ulp_delta(left: float, right: float) -> int:
    """Signed distance in the ordered binary32 representation."""
    return ordered_bits(left) - ordered_bits(right)


def number(text: str, context: str) -> float:
    try:
        result = float(text)
    except ValueError as exc:
        raise InventoryError(f"{context}: not a decimal number: {text!r}") from exc
    if not math.isfinite(result):
        raise InventoryError(f"{context}: non-finite value {text!r}")
    try:
        return binary32(result)
    except InventoryError as exc:
        raise InventoryError(f"{context}: outside binary32 range: {text!r}") from exc


def parse_report(path: Path) -> dict[str, object]:
    try:
        root = ET.parse(path).getroot()
    except (ET.ParseError, OSError) as exc:
        raise InventoryError(f"{path}: cannot parse XML: {exc}") from exc
    if root.tag != "stat":
        raise InventoryError(f"{path}: root is {root.tag!r}, expected 'stat'")
    stat = root
    sections: dict[str, list[dict[str, object]]] = {}
    for section in SECTION_TAGS:
        parent = stat.find(section)
        if parent is None:
            raise InventoryError(f"{path}: missing stat/{section}")
        items = list(parent)
        if len(items) != len(VENDOR_METRICS):
            raise InventoryError(
                f"{path}: stat/{section} has {len(items)} rows, "
                f"expected {len(VENDOR_METRICS)}"
            )
        parsed: list[dict[str, object]] = []
        for ordinal, (item, (expected_id, expected_title)) in enumerate(
                zip(items, VENDOR_METRICS)):
            if tuple(child.tag for child in item) != FIELD_TAGS:
                raise InventoryError(
                    f"{path}: stat/{section}[{ordinal}] child order is "
                    f"{tuple(child.tag for child in item)!r}"
                )
            fields = {child.tag: (child.text or "").strip() for child in item}
            if fields["id"] != expected_id or fields["title"] != expected_title:
                raise InventoryError(
                    f"{path}: stat/{section}[{ordinal}] is "
                    f"{fields['id']!r}/{fields['title']!r}, expected "
                    f"{expected_id!r}/{expected_title!r}"
                )
            row: dict[str, object] = {
                "ordinal": ordinal, "id": fields["id"], "title": fields["title"],
            }
            for field in NUMERIC_FIELDS:
                row[field] = number(fields[field], f"{path.name}:stat/{section}[{ordinal}].{field}")
            parsed.append(row)
        sections[section] = parsed
    return sections


def discover(root: Path) -> list[tuple[str, Path]]:
    if not root.is_dir():
        raise InventoryError(f"result root is not a directory: {root}")
    found: list[tuple[str, Path]] = []
    for directory in sorted(root.iterdir(), key=lambda p: p.name):
        if not directory.is_dir() or not (
                directory.name.startswith("sdk-") or directory.name.startswith("skd-")):
            continue
        candidates = sorted(directory.glob("*_M.xml"))
        if len(candidates) != 1:
            raise InventoryError(
                f"{directory}: expected exactly one *_M.xml, found {len(candidates)}"
            )
        found.append((directory.name, candidates[0]))
    if not found:
        raise InventoryError(f"no sdk-*/skd-* report XML found below {root}")
    return found


def analyze(root: Path) -> dict[str, object]:
    discovered = discover(root)
    sources: list[dict[str, object]] = []
    windows: list[tuple[str, str, list[dict[str, object]]]] = []
    zero_counts = [{field: 0 for field in NUMERIC_FIELDS} for _ in VENDOR_METRICS]
    for run, path in discovered:
        raw = path.read_bytes()
        sources.append({
            "run": run, "source": path.relative_to(root).as_posix(),
            "bytes": len(raw), "sha256": hashlib.sha256(raw).hexdigest(),
        })
        parsed = parse_report(path)
        for section in SECTION_TAGS:
            rows = parsed[section]
            assert isinstance(rows, list)
            windows.append((run, section, rows))
            for row in rows:
                ordinal = int(row["ordinal"])
                for field in NUMERIC_FIELDS:
                    if row[field] == 0.0:
                        zero_counts[ordinal][field] += 1

    raw_total = raw_nonzero = raw_exact_signed = raw_zero_m = 0
    raw_mismatches: list[dict[str, object]] = []
    percent_total = percent_exact = percent_within_two = 0
    percent_max_abs_ulp = 0
    percent_max_rel = 0.0
    percent_mismatches: list[dict[str, object]] = []
    mirror_stats: dict[str, dict[str, object]] = {
        metric_id: {
            "metric_id": metric_id, "shown_ordinal": shown,
            "raw_ordinal": raw_ordinal, "fields": list(MIRROR_FIELDS),
            "total": 0, "exact": 0, "within_two_ulp": 0,
        }
        for shown, raw_ordinal, metric_id in MIRRORS
    }
    mirror_mismatches: list[dict[str, object]] = []
    f9_m_total = f9_m_exact = 0
    f9_m_mismatches: list[dict[str, object]] = []
    f9_ordered = 0

    for run, section, rows in windows:
        for row in rows:
            ordinal = int(row["ordinal"])
            m = float(row["M"])
            s = float(row["S"])
            vi = float(row["Vi"])
            if RAW_FIRST <= ordinal <= RAW_LAST:
                raw_total += 1
                if m == 0.0:
                    raw_zero_m += 1
                    if vi != 0.0:
                        raw_mismatches.append({
                            "run": run, "section": section, "ordinal": ordinal,
                            "reason": "M is zero but Vi is not zero",
                            "M": m, "S": s, "Vi": vi,
                        })
                else:
                    raw_nonzero += 1
                    expected = binary32(s / m)
                    if vi == expected:
                        raw_exact_signed += 1
                    else:
                        raw_mismatches.append({
                            "run": run, "section": section, "ordinal": ordinal,
                            "reason": "Vi differs from binary32(S/M)",
                            "M": m, "S": s, "Vi": vi, "expected": expected,
                        })
            if ordinal in PERCENT_ORDINALS:
                percent_total += 1
                expected = binary32(binary32(s / m) * 100.0)
                delta = ulp_delta(vi, expected)
                if delta == 0:
                    percent_exact += 1
                if abs(delta) <= 2:
                    percent_within_two += 1
                else:
                    percent_mismatches.append({
                        "run": run, "section": section, "ordinal": ordinal,
                        "Vi": vi, "recomputed": expected, "ulp_delta": delta,
                    })
                percent_max_abs_ulp = max(percent_max_abs_ulp, abs(delta))
                if vi != 0.0:
                    percent_max_rel = max(percent_max_rel, abs(vi - expected) / abs(vi))
        for shown, raw_ordinal, metric_id in MIRRORS:
            top = rows[shown]
            raw_row = rows[raw_ordinal]
            entry = mirror_stats[metric_id]
            for field in MIRROR_FIELDS:
                expected = binary32(float(raw_row[field]) * 100.0)
                actual = float(top[field])
                entry["total"] += 1
                if actual == expected:
                    entry["exact"] += 1
                if abs(ulp_delta(actual, expected)) <= 2:
                    entry["within_two_ulp"] += 1
                else:
                    mirror_mismatches.append({
                        "run": run, "section": section, "metric_id": metric_id,
                        "field": field, "raw": raw_row[field], "shown": actual,
                        "expected": expected,
                    })
        f6_s = float(rows[32]["S"])
        f9_m = float(rows[35]["M"])
        expected_f9_m = binary32(f6_s * 10.0)
        f9_m_total += 1
        if f9_m == expected_f9_m:
            f9_m_exact += 1
        else:
            f9_m_mismatches.append({
                "run": run, "section": section, "F6.S": f6_s,
                "F9.M": f9_m, "expected": expected_f9_m,
                "ulp_delta": ulp_delta(f9_m, expected_f9_m),
            })
        f9 = rows[35]
        if float(f9["CMin"]) <= float(f9["M"]) <= float(f9["CMax"]):
            f9_ordered += 1

    mirrors = list(mirror_stats.values())
    mirror_total = sum(int(entry["total"]) for entry in mirrors)
    mirror_exact = sum(int(entry["exact"]) for entry in mirrors)
    rows_inventory = []
    for ordinal, (metric_id, title) in enumerate(VENDOR_METRICS):
        rows_inventory.append({
            "ordinal": ordinal, "id": metric_id, "title": title,
            "observations": len(windows),
            "zero_counts": {field: count for field, count in zero_counts[ordinal].items() if count},
        })
    duplicate_ids = [
        {"id": metric_id, "ordinals": [i for i, (candidate, _) in enumerate(VENDOR_METRICS) if candidate == metric_id]}
        for metric_id in sorted({metric_id for metric_id, _ in VENDOR_METRICS})
        if sum(candidate == metric_id for candidate, _ in VENDOR_METRICS) > 1
    ]
    return {
        "schema": SCHEMA,
        "scope": "vendor_M_xml_stat_rows_read_only",
        "source": {
            "root": root.as_posix(), "reports": len(discovered), "windows": len(windows),
            "windows_per_report": len(SECTION_TAGS), "rows": len(windows) * len(VENDOR_METRICS),
            "unique_ids": len({metric_id for metric_id, _ in VENDOR_METRICS}),
            "unique_id_title_pairs": len(VENDOR_METRICS),
            "files": sources,
        },
        "structure": {
            "section_tags": list(SECTION_TAGS), "child_tags": list(FIELD_TAGS),
            "numeric_fields": list(NUMERIC_FIELDS),
            "numeric_cells": len(windows) * len(VENDOR_METRICS) * len(NUMERIC_FIELDS),
            "all_numeric_cells_finite_binary32": True,
            "duplicate_ids": duplicate_ids,
        },
        "rows": rows_inventory,
        "relations": {
            "raw_factor_rows_Vi": {
                "ordinals": [RAW_FIRST, RAW_LAST], "rule": "M != 0: Vi == binary32(S/M); M == 0: Vi == 0",
                "total": raw_total, "nonzero_M": raw_nonzero,
                "exact_signed": raw_exact_signed, "zero_M": raw_zero_m,
                "zero_M_with_zero_Vi": raw_zero_m - len([x for x in raw_mismatches if x["reason"].startswith("M is zero")]),
                "mismatches": raw_mismatches,
            },
            "percent_scale_rows_Vi_recomputed_from_displayed_M_S": {
                "ordinals": list(PERCENT_ORDINALS),
                "rule": "recompute binary32(binary32(S/M) * 100) from the displayed M and S; approximate, not an exact identity",
                "total": percent_total, "exact": percent_exact,
                "within_two_ulp": percent_within_two, "max_abs_ulp": percent_max_abs_ulp,
                "max_relative_error": percent_max_rel, "beyond_two_ulp": percent_mismatches,
            },
            "shown_to_raw_non_F9": report_mirrors(
                "shown_to_raw_non_F9", [e for e in mirrors if e["metric_id"] != "VI_VAR_STAT_RES_F9"]),
            "shown_to_raw_F9": report_mirrors(
                "shown_F9", [e for e in mirrors if e["metric_id"] == "VI_VAR_STAT_RES_F9"]),
            "all_shown_fields": {
                "rule": "binary32(shown.field) == binary32(raw.field * 100)",
                "total": mirror_total, "exact": mirror_exact,
                "within_two_ulp": sum(int(entry["within_two_ulp"]) for entry in mirrors),
                "mismatches": mirror_mismatches,
            },
            "F9_raw_M_from_F6_raw_S": {
                "rule": "binary32(F9.M) == binary32(F6.S * 10)",
                "total": f9_m_total, "exact": f9_m_exact,
                "within_two_ulp": sum(abs(ulp_delta(float(x["F9.M"]), float(x["expected"]))) <= 2 for x in f9_m_mismatches) + f9_m_exact,
                "mismatches": f9_m_mismatches,
            },
            "F9_observed_enclosure": {
                "rule": "F9 raw CMin <= raw M <= raw CMax",
                "total": f9_m_total, "satisfied": f9_ordered,
            },
        },
        "not_established": [
            "physical units, validity ranges, or clinical meaning of the named metrics",
            "what the serialized M/M1/M2 window labels select or how their samples are partitioned",
            "internal algorithms for F9.S, CMin, CMax, or any displayed summary without an exact raw twin",
            "histogram, history, logarithmic, FT, correlation, XLSM, PDF, Aura, or other non-stat report sections",
            "report rendering, capture scheduling, GUI behavior, or any change to C acceptance progress",
        ],
    }


def report_mirrors(rule: str, entries: list[dict[str, object]]) -> dict[str, object]:
    return {
        "rule": rule, "total": sum(int(e["total"]) for e in entries),
        "exact": sum(int(e["exact"]) for e in entries),
        "within_two_ulp": sum(int(e["within_two_ulp"]) for e in entries), "pairs": entries,
    }


def write_atomic(path: Path, text: str) -> None:
    temporary: str | None = None
    try:
        with tempfile.NamedTemporaryFile(
            mode="w", encoding="utf-8", newline="\n", dir=path.parent,
            prefix=f".{path.name}.", suffix=".tmp", delete=False,
        ) as stream:
            temporary = stream.name
            stream.write(text)
            stream.flush()
            os.fsync(stream.fileno())
        os.replace(temporary, path)
        temporary = None
    finally:
        if temporary is not None:
            try:
                os.unlink(temporary)
            except OSError:
                pass


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", required=True, type=Path,
                        help="result directory containing sdk-*/ or skd-*/ report folders")
    parser.add_argument("--output", type=Path,
                        help="JSON destination; omit to write to stdout")
    args = parser.parse_args()
    try:
        report = analyze(args.root)
        text = json.dumps(report, ensure_ascii=False, indent=2, allow_nan=False) + "\n"
        if args.output is None:
            sys.stdout.write(text)
        else:
            write_atomic(args.output, text)
    except (InventoryError, OSError, UnicodeError, ValueError, struct.error) as exc:
        print(f"REPORT_XML_INVENTORY_ERROR {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
