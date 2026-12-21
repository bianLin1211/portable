#!/usr/bin/env python3
"""Read-only R22 inventory; this does not reconstruct report histogram counts."""
from __future__ import annotations

import argparse
from decimal import Decimal
import hashlib
import json
from pathlib import Path
import xml.etree.ElementTree as ET

SCHEMA = "vibra.native-histh-export-path-audit/v1"
SAMPLED_IDS = (122, 123, 135, 136)
NEIGHBOUR_IDS = (131, 133, 137, 139)


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def summarize_counts(values: list[int]) -> dict:
    nonzero = [i for i, value in enumerate(values) if value != 0]
    if not nonzero:
        return {"nonzero_bins": 0, "total": 0, "first_nonzero": None,
                "last_nonzero": None, "peak_bin": None, "peak": 0}
    peak_bin = max(nonzero, key=lambda i: (values[i], -i))
    return {
        "nonzero_bins": len(nonzero),
        "total": sum(values),
        "first_nonzero": nonzero[0],
        "last_nonzero": nonzero[-1],
        "peak_bin": peak_bin,
        "peak": values[peak_bin],
    }


def inspect_raw(path: Path) -> dict:
    data = json.loads(path.read_text(encoding="utf-8"))
    histograms = {item["id"]: item for item in data["histograms"]}
    def one(identifier: int) -> dict:
        raw = histograms[identifier]["raw_values"]
        if len(raw) != 256 or any(type(v) is not int for v in raw):
            raise ValueError(f"raw GetStatHist {identifier} is not int[256]")
        return summarize_counts(raw)
    return {
        "probe_sha256": sha256(path),
        "scheduled_getstat_hist_ids": [122, 135, 123, 136],
        "scheduled_id_summaries": {str(i): one(i) for i in SAMPLED_IDS},
        "neighbouring_dense_ids": [131, 133, 137, 139],
        "neighbour_summaries": {str(i): one(i) for i in NEIGHBOUR_IDS},
        "scope": "one synthetic gray/color oracle probe; not the input footage for the native reports below",
    }


def inspect_reports(root: Path) -> dict:
    reports = {}
    directories = sorted(
        p for p in root.iterdir()
        if p.is_dir() and (p.name.startswith("sdk-") or p.name.startswith("skd-"))
    )
    if len(directories) != 8:
        raise ValueError(f"expected eight native SDK directories, found {len(directories)}")
    for directory in directories:
        paths = list(directory.glob("*_histH.xml"))
        if len(paths) != 1:
            raise ValueError(f"expected one native histH XML in {directory.name}")
        doc = ET.parse(paths[0]).getroot()
        if doc.tag != "hist":
            raise ValueError(f"unexpected root {doc.tag}")
        blocks = doc.findall("BLOCK")
        aligned = doc.find("ALIGNED")
        unaligned = doc.find("UNALIGNED")
        if len(blocks) != 2 or aligned is None or unaligned is None:
            raise ValueError(f"incomplete native report {directory.name}")
        def axis(doc_node: ET.Element) -> dict[str, list[int]]:
            series: dict[str, dict[int, int]] = {"0": {}, "1": {}}
            for node in doc_node.findall("V"):
                h, n = node.get("h"), node.get("n")
                number = Decimal(node.text)
                if not number.is_finite() or number != number.to_integral_value():
                    raise ValueError(f"non-integral native count in {directory.name}")
                value = int(number)
                if h not in series or n is None or int(n) in series[h] or value < 0:
                    raise ValueError(f"invalid native V node in {directory.name}")
                series[h][int(n)] = value
            if any(set(s) != set(range(256)) for s in series.values()):
                raise ValueError(f"native bins incomplete in {directory.name}")
            return {h: [s[i] for i in range(256)] for h, s in series.items()}
        a = axis(aligned)
        u = axis(unaligned)
        if a != u:
            raise ValueError(f"native ALIGNED != UNALIGNED in {directory.name}")
        by_block = {}
        for index, block in enumerate(blocks):
            # In these native reports the ordered ALIGNED h series accompany
            # the ordered BLOCK headings: h=0 is N_B0 and h=1 is F_B0.
            series = str(index)
            values = a[series]
            summary = summarize_counts(values)
            block_peak = int(Decimal(block.findtext("vMax")))
            block_bin = int(Decimal(block.findtext("xMax")))
            if summary["peak"] != block_peak or summary["peak_bin"] != block_bin:
                raise ValueError(f"report peak does not identify ordered block in {directory.name}")
            by_block[block.get("name")] = {series: summary}
        reports[directory.name] = {"histh_sha256": sha256(paths[0]), "blocks": by_block}
    return reports


def build(result_root: Path, baseline: Path, evidence_dir: Path) -> dict:
    evidence = {}
    for name in (
        "native_hist_export_r22_scheduler.txt",
        "native_hist_export_r22_mapping.txt",
        "native_hist_export_r22_report_writer.txt",
        "native_hist_export_r22_preprocess.txt",
    ):
        path = evidence_dir / name
        evidence[name] = sha256(path)
    return {
        "schema": SCHEMA,
        "raw_getstat_hist": inspect_raw(baseline),
        "native_reports": inspect_reports(result_root),
        "static_evidence_sha256": evidence,
        "facts": {
            "scheduler": "FUN_1800176c0 at VA 0x1800176c0: for event 0x3a, requests GetStatHist IDs 122, 135, 123, 136 into configured channel indices",
            "mapping": "FUN_180017db0 scans configured channel records (stride 0x118) and matches the identifier at offset 0x88",
            "sample_capture": "FUN_180015330 calls GetStatHist, converts 256 integer results to binary32, clears element 255, and appends a timestamped node",
            "report_accumulation": "FUN_180016170 drains channel nodes, sums matching float count arrays, copies into the channel output buffer, and calls FUN_180013960",
            "statistics_boundary": "R21 recovers the downstream population moments and printed M/D/S for native report counts; it does not recover count generation",
        },
        "not_established": [
            "The channel-to-report h-series assignment is not proven.",
            "How sparse per-frame samples densify over time, the inclusion window, window reset rules, and exact frame alignment are not proven.",
            "Separate synthetic probe totals cannot be compared numerically with a different native report run.",
            "No production histogram-count producer or final _histH.xml is claimed by this audit.",
        ],
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--baseline", type=Path, required=True)
    parser.add_argument("--result-root", type=Path, required=True)
    parser.add_argument("--evidence-dir", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    report = build(args.result_root, args.baseline, args.evidence_dir)
    args.output.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"OK {SCHEMA}: reports={len(report['native_reports'])} raw_ids={len(report['raw_getstat_hist']['scheduled_id_summaries'])}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
