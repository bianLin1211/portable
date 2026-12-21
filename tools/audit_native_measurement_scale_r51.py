#!/usr/bin/env python3
"""Read-only audit of the three observed native measurement factor groups.

The native M/M1/M2 tables contain two rows each for F5X, F6 and F9.  In every
observed group the first row's M/S/Vi triple is binary32(second triple * 100).
For the base occurrence, F9.M is binary32(10 * F6.S).  This script verifies
those relations on captured native XML; it neither measures factors nor makes
portable candidates from another run numerically equal to native results.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import struct
import sys
import xml.etree.ElementTree as ET
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[2]
SCHEMA = "vibra.native-measurement-scale-r51/v1"
FIELDS = ("M", "S", "Vi")
GROUPS = ("M", "M1", "M2")
TARGETS = ("F5X", "F6", "F9")
EXPECTED_IDS = (
    "VI_VAR_FPSIN", "VI_VAR_FPSOUTF", "VI_VAR_FPSOUTR",
    "VI_VAR_STAT_RES_P7", "VI_VAR_STAT_RES_P6", "VI_VAR_STAT_RES_F5X",
    "VI_VAR_STAT_RES_P19", "VI_VAR_STAT_RES_P16", "VI_VAR_STAT_RES_P17",
    "VI_VAR_STAT_RES_P8", "VI_VAR_STAT_RES_P18", "VI_VAR_STAT_RES_F6",
    "VI_VAR_STAT_RES_F9", "VI_VAR_STAT_RES_P21", "VI_VAR_STAT_RES_P22",
    "VI_VAR_STAT_RES_P23", "VI_VAR_STAT_RES_P26", "VI_VAR_STAT_RES_P27",
    "VI_VAR_STAT_RES_A1X", "VI_VAR_STAT_RES_A1", "VI_VAR_STAT_RES_A2",
    "VI_VAR_STAT_RES_A3", "VI_VAR_STAT_RES_A4X", "VI_VAR_STAT_RES_A4",
    "VI_VAR_STAT_RES_F1X", "VI_VAR_STAT_RES_F1D", "VI_VAR_STAT_RES_F1",
    "VI_VAR_STAT_RES_F2", "VI_VAR_STAT_RES_F3", "VI_VAR_STAT_RES_F4",
    "VI_VAR_STAT_RES_F5X", "VI_VAR_STAT_RES_F5", "VI_VAR_STAT_RES_F6",
    "VI_VAR_STAT_RES_F7", "VI_VAR_STAT_RES_F8", "VI_VAR_STAT_RES_F9",
    "VI_VAR_STAT_RES_S1", "VI_VAR_STAT_RES_S2", "VI_VAR_STAT_RES_S3",
    "VI_VAR_STAT_RES_S4", "VI_VAR_STAT_RES_S5", "VI_VAR_STAT_RES_S6",
    "VI_VAR_STAT_RES_S7", "VI_VAR_STAT_RES_P1", "VI_VAR_STAT_RES_P2",
    "VI_VAR_STAT_RES_P3", "VI_VAR_STAT_RES_P4", "VI_VAR_STAT_RES_P29",
    "VI_VAR_STAT_RES_P30", "VI_VAR_STAT_RES_P36",
)
PINNED = {
    "analysis/native_report_r41/native_M.xml": (715105, "25de871dd2735b512f2e26015b259e301e4ced6eca4196bdca1c3e7fc4cb003b"),
    "analysis/native_callback_values_r50/run_a_M.xml": (715356, "c96d321be6341cd5690009dc1b492742bae2f5c33bccba651aa61009efb04b4c"),
    "analysis/native_callback_values_r50/run_b_M.xml": (715139, "8bc4ce5b5e75bbaacf473ff25594cbc241585d339922849bf56368e3d9765608"),
}
PORTABLE_BASELINE = "analysis/native_report_r42/portable_native_baseline.json"
R50_AUDIT = "analysis/native_callback_values_r50/audit.json"


class AuditError(ValueError):
    """The observed native relation or an input invariant was violated."""


def binary32(value: float) -> float:
    return struct.unpack("<f", struct.pack("<f", float(value)))[0]


def bits(value: float) -> int:
    return struct.unpack("<I", struct.pack("<f", binary32(value)))[0]


def encode(value: float) -> dict[str, Any]:
    return {"value": binary32(value), "binary32_bits": f"0x{bits(value):08X}"}


def parse_rows(group: ET.Element, name: str) -> list[tuple[str, dict[str, float]]]:
    rows = list(group)
    if len(rows) != 50:
        raise AuditError(f"{name} must contain 50 items")
    parsed = []
    for index, row in enumerate(rows):
        identifier = row.findtext("id")
        if identifier != EXPECTED_IDS[index]:
            raise AuditError(f"{name} item {index} has unexpected id")
        values = {}
        for field in FIELDS:
            text = row.findtext(field)
            if text is None:
                raise AuditError(f"{name} item {index} lacks {field}")
            try:
                value = binary32(float(text))
            except (TypeError, ValueError, OverflowError) as exc:
                raise AuditError(f"{name} item {index} has invalid {field}") from exc
            if not math.isfinite(value):
                raise AuditError(f"{name} item {index} has non-finite {field}")
            values[field] = value
        parsed.append((identifier, values))
    return parsed


def analyze_group(group: ET.Element, name: str) -> dict[str, Any]:
    rows = parse_rows(group, name)
    base: dict[str, dict[str, Any]] = {}
    companion: dict[str, dict[str, Any]] = {}
    checks = []
    for target in TARGETS:
        identifier = f"VI_VAR_STAT_RES_{target}"
        hits = [values for key, values in rows if key == identifier]
        if len(hits) != 2:
            raise AuditError(f"{name} {target} must occur exactly twice")
        raw_companion, base_row = hits
        for field in FIELDS:
            scaled = binary32(base_row[field] * 100.0)
            if bits(scaled) != bits(raw_companion[field]):
                raise AuditError(f"{name} {target}.{field} is not binary32(base * 100)")
            checks.append({
                "factor": target, "field": field,
                "base": encode(base_row[field]), "companion": encode(raw_companion[field]),
                "companion_equals_binary32_base_times_100": True,
            })
        base[target] = {field: encode(base_row[field]) for field in FIELDS}
        companion[target] = {field: encode(raw_companion[field]) for field in FIELDS}
    expected_f9_m = binary32(base["F6"]["S"]["value"] * 10.0)
    observed_f9_m = base["F9"]["M"]["value"]
    if bits(expected_f9_m) != bits(observed_f9_m):
        raise AuditError(f"{name} F9.M is not binary32(10 * base F6.S)")
    return {
        "base_occurrence": base,
        "x100_companion_occurrence": companion,
        "scale_checks": checks,
        "f9m_from_f6s": {
            "expected": encode(expected_f9_m), "observed": encode(observed_f9_m),
            "exact_binary32": True,
        },
    }


def analyze_document(path: Path, expected: tuple[int, str] | None = None) -> dict[str, Any]:
    data = path.read_bytes()
    digest = hashlib.sha256(data).hexdigest()
    if expected is not None and (len(data), digest) != expected:
        raise AuditError(f"pinned input changed: {path}")
    try:
        root = ET.fromstring(data)
    except ET.ParseError as exc:
        raise AuditError(f"invalid XML: {path}") from exc
    if root.tag != "stat":
        raise AuditError("native measurement root is not stat")
    groups = {}
    for name in GROUPS:
        group = root.find(name)
        if group is None or group.tag != name:
            raise AuditError(f"missing {name} group")
        groups[name] = analyze_group(group, name)
    return {
        "bytes": len(data), "sha256": digest, "groups": groups,
        "scale_fields_verified": sum(len(groups[g]["scale_checks"]) for g in GROUPS),
    }


def compare_portable(baseline_path: Path, native: dict[str, Any]) -> dict[str, Any]:
    raw = json.loads(baseline_path.read_text(encoding="utf-8"))
    factors = {entry["symbol"]: entry
               for entry in raw["portable"]["existing_measured_factor_candidates"]["factors"]}
    if set(factors) != {"F6.S", "F9.M"}:
        raise AuditError("portable baseline does not contain the two candidate entries")
    # The portable baseline has no corresponding run-specific native group.
    # Compare with the base occurrence of native M only as a non-equality
    # diagnostic; equal-looking units are not row alignment.
    native_m = native["groups"]["M"]["base_occurrence"]
    result = {}
    for symbol, factor, native_value in (
        ("F6.S", "F6", native_m["F6"]["S"]),
        ("F9.M", "F9", native_m["F9"]["M"]),
    ):
        entry = factors[symbol]
        candidate = binary32(entry["value"])
        candidate_bits = bits(candidate)
        if candidate_bits != int(entry["binary32_bits"], 16):
            raise AuditError(f"portable baseline {symbol} bits disagree")
        result[symbol] = {
            "portable": encode(candidate), "native_M_base": native_value,
            "exact_binary32_equal": candidate_bits == int(native_value["binary32_bits"], 16),
        }
    return {
        "baseline": str(baseline_path), "baseline_sha256": hashlib.sha256(baseline_path.read_bytes()).hexdigest(),
        "entries": result, "exact_matches": sum(v["exact_binary32_equal"] for v in result.values()),
        "scope": "independent runs and windows; non-equality is not a formula disproof",
    }


def compare_r50_link(path: Path, documents: list[dict[str, Any]]) -> dict[str, Any]:
    """Check that the base M occurrences are the values R50 saw grouped."""
    raw = json.loads(path.read_text(encoding="utf-8"))
    document_for_run = {"run_a": min(1, len(documents) - 1), "run_b": min(2, len(documents) - 1)}
    linked = []
    for run, index in document_for_run.items():
        observed = raw["runs"][run]["direct_vs_grouped"]
        for factor, detail in observed.items():
            field = {"F6": "M", "F9": "M"}[factor]
            native = documents[index]["groups"]["M"]["base_occurrence"][factor][field]
            native_bits = int(native["binary32_bits"], 16)
            if int(detail["report_bits"], 16) != native_bits:
                raise AuditError(f"R50 {run} {factor} report bits disagree with native base M")
            matches = detail["grouped_matches"]
            if not matches or any(int(item["bits"], 16) != native_bits for item in matches):
                raise AuditError(f"R50 {run} {factor} grouped match disagrees with native base M")
            linked.append({
                "run": run, "factor": factor, "native_M_field": f"{factor}.{field}",
                "binary32_bits": native["binary32_bits"], "grouped_matches": len(matches),
                "id_sub_id": sorted({(item["id"], item["sub_id"]) for item in matches}),
                "all_grouped_matches_exact": True,
            })
    return {
        "audit_path": str(path), "audit_sha256": hashlib.sha256(path.read_bytes()).hexdigest(),
        "linked_groups": linked, "exact_linked_groups": len(linked),
        "exact_grouped_samples": sum(item["grouped_matches"] for item in linked),
    }


def audit(paths: list[Path], portable_baseline: Path | None, pinned: bool = False,
          r50_audit: Path | None = None) -> dict[str, Any]:
    documents = []
    for path in paths:
        key = path.as_posix()
        try:
            relative = path.resolve().relative_to(ROOT).as_posix()
        except ValueError:
            relative = key
        expected = PINNED.get(relative) if pinned else None
        if pinned and expected is None:
            raise AuditError(f"unexpected pinned input: {relative}")
        documents.append({"path": key, **analyze_document(path, expected)})
    if not documents:
        raise AuditError("at least one native M document is required")
    canonical = [
        {g: d["groups"][g]["base_occurrence"] for g in GROUPS} for d in documents
    ]
    identical = all(value == canonical[0] for value in canonical)
    result: dict[str, Any] = {
        "schema": SCHEMA, "documents": documents,
        "document_count": len(documents),
        "group_count": len(documents) * len(GROUPS),
        "scale_triplets_verified": sum(d["scale_fields_verified"] for d in documents) // len(FIELDS),
        "scale_fields_verified": sum(d["scale_fields_verified"] for d in documents),
        "native_f9m_relation_rows": len(documents) * len(GROUPS),
        "native_f9m_relation_all_exact": True,
        "native_base_groups_identical_across_documents": identical,
        "native_f6f9_base_tables_identical_across_documents": all(
            all(d["groups"][g]["base_occurrence"][f] == documents[0]["groups"][g]["base_occurrence"][f]
                for g in GROUPS for f in ("F6", "F9")) for d in documents
        ),
        "limits": [
            "The audit reads captured vendor XML; it does not generate factors or histograms.",
            "The base occurrence is identified by its exact x100 companion and matches the transient grouped value observed in R50; this is not a complete unit contract for unrelated factors.",
            "The portable baseline is an independent run/window; zero exact matches here neither proves nor disproves its upstream behavior.",
            "These observations do not satisfy either XML output acceptance item for the portable offline and live routes.",
        ],
    }
    if portable_baseline is not None:
        result["portable_baseline_diagnostic"] = compare_portable(portable_baseline, documents[0])
        for factor, field in (("F6", "S"), ("F9", "M")):
            if not all(d["groups"]["M"]["base_occurrence"][factor][field] ==
                       documents[0]["groups"]["M"]["base_occurrence"][factor][field] for d in documents):
                raise AuditError("native M compared factor changed; portable comparison ambiguous")
    if r50_audit is not None:
        result["r50_grouped_value_link"] = compare_r50_link(r50_audit, documents)
    return result


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--native-m", action="append", type=Path, help="native M XML; omit for three pinned captures")
    parser.add_argument("--portable-baseline", type=Path, default=ROOT / PORTABLE_BASELINE)
    parser.add_argument("--r50-audit", type=Path, default=ROOT / R50_AUDIT)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args(argv)
    try:
        paths = args.native_m or [ROOT / p for p in PINNED]
        result = audit(paths, args.portable_baseline, pinned=args.native_m is None, r50_audit=args.r50_audit)
        text = json.dumps(result, ensure_ascii=False, indent=2, allow_nan=False) + "\n"
        if args.output is not None:
            args.output.write_text(text, encoding="utf-8", newline="\n")
        diagnostic = result.get("portable_baseline_diagnostic", {})
        print(f"OK {SCHEMA}: docs={result['document_count']} groups={result['group_count']} "
              f"scale_triplets={result['scale_triplets_verified']} relation_rows={result['native_f9m_relation_rows']} "
              f"exact=True identical={result['native_base_groups_identical_across_documents']} "
              f"portable_matches={diagnostic.get('exact_matches', 'not_compared')} "
              f"r50_linked_groups={result.get('r50_grouped_value_link', {}).get('exact_linked_groups', 'not_compared')}")
        return 0
    except (AuditError, OSError, KeyError, TypeError, ValueError, json.JSONDecodeError) as exc:
        print(f"FAIL {SCHEMA}: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
