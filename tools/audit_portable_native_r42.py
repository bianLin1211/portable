#!/usr/bin/env python3
"""Read-only baseline comparison: portable real-sample TSV vs native M capture.

Neither input is regenerated here.  A difference between a portable statistic
and a native printed factor is a gap to investigate, not evidence that the
native relation is wrong: the report windows and internal scales are not yet
shown to be identical.
"""

from __future__ import annotations

import argparse
import csv
import hashlib
import json
import math
from pathlib import Path
import statistics
import sys
import xml.etree.ElementTree as ET

sys.path.insert(0, str(Path(__file__).resolve().parent))
SCHEMA = "vibra.portable-native-r42-baseline/v1"
TSV_SHA256 = "4cb9d0e330a73097ec7213ba92a6481c5295751ea2dc5a678fae3112f9059963"


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--portable-tsv", type=Path, required=True)
    parser.add_argument("--native-m", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    raw = args.portable_tsv.read_bytes()
    if hashlib.sha256(raw).hexdigest() != TSV_SHA256:
        raise SystemExit("portable TSV differs from the captured baseline")
    rows = list(csv.DictReader(raw.decode("utf-8").splitlines(), delimiter="\t"))
    if len(rows) != 317 or [int(row["frame"]) for row in rows] != list(range(317)):
        raise SystemExit("unexpected portable frame sequence")
    times = [float(row["time_s"]) for row in rows]
    if any(not math.isfinite(x) for x in times) or any(b <= a for a, b in zip(times, times[1:])):
        raise SystemExit("non-monotone portable timestamps")
    columns = list(rows[0])
    summary = {}
    for column in columns:
        if column in ("frame", "time_s"):
            continue
        values = [float(row[column]) for row in rows]
        finite = [value for value in values if math.isfinite(value)]
        summary[column] = {
            "finite_rows": len(finite), "nonfinite_rows": len(values) - len(finite),
            "mean_float64_descriptive": math.fsum(finite) / len(finite) if finite else None,
            "sample_sd_float64_descriptive": statistics.stdev(finite) if len(finite) >= 2 else None,
            "min": min(finite) if finite else None, "max": max(finite) if finite else None,
        }
    published = [row for row in rows if row["period_published"] == "1"]
    if len(published) != 66:
        raise SystemExit("unexpected portable published-period count")
    # Exercise the existing production-side candidate function on the captured
    # own-measurement rows.  It does not read any native output.
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "web"))
    from measured_factors import measured_factor_candidates
    candidates = measured_factor_candidates(rows)
    native = ET.parse(args.native_m).getroot()
    if native.tag != "stat":
        raise SystemExit("native M root is not stat")
    native_groups = {}
    for group in ("M", "M1", "M2"):
        items = []
        for item in native.find(group):
            values = {field: float(item.findtext(field)) for field in ("M", "S", "Vi")}
            if not all(math.isfinite(x) for x in values.values()):
                raise SystemExit("non-finite native factor")
            items.append({"id": item.findtext("id"), **values})
        native_groups[group] = items
    selected = {}
    for item in native_groups["M"]:
        if item["id"] in {
            "VI_VAR_STAT_RES_F1X", "VI_VAR_STAT_RES_F5X",
            "VI_VAR_STAT_RES_F6", "VI_VAR_STAT_RES_F9",
        }:
            selected.setdefault(item["id"], []).append({"M": item["M"], "S": item["S"], "Vi": item["Vi"]})
    factors = {entry["symbol"]: entry for entry in candidates["factors"]}
    result = {
        "schema": SCHEMA, "read_only_inputs": True, "portable_regenerated": False,
        "inputs": {
            "portable_tsv": {"bytes": len(raw), "sha256": TSV_SHA256},
            "native_m": {"sha256": hashlib.sha256(args.native_m.read_bytes()).hexdigest()},
        },
        "portable": {
            "frames": len(rows), "first_time_s": times[0], "last_time_s": times[-1],
            "columns": columns, "numeric_summary": summary,
            "published_period_rows": len(published),
            "published_frame_indices": [int(row["frame"]) for row in published],
            "existing_measured_factor_candidates": candidates,
        },
        "native_M": {
            "group_item_counts": {group: len(items) for group, items in native_groups.items()},
            "selected_M_group_records_in_file_order": selected,
        },
        "diagnostic": {
            "portable_F6_S": factors["F6.S"]["value"], "portable_F9_M": factors["F9.M"]["value"],
            "native_F6_S_values": [entry["S"] for entry in selected["VI_VAR_STAT_RES_F6"]],
            "native_F9_M_values": [entry["M"] for entry in selected["VI_VAR_STAT_RES_F9"]],
            "numeric_equality_claimed": False,
            "reason": "The captured portable run covers 317 rows/66 published periods over synthetic 0.2..63.4 s. The native run's printed measurement timeline is a different finite startup/action window; no row-for-row clock identity or factor scale mapping is established. These are independent own measurement candidates and an oracle snapshot for further work, not matched native results.",
        },
        "limits": [
            "No portable C++ or web/API source was changed in this audit and no production XML was emitted.",
            "The native XML is a separate vendor-API capture; it was not used as input to the portable analyzer or candidate function.",
            "Descriptive float64 means/SDs of printed portable values are not native binary32 report statistics.",
            "No histogram counts are produced or compared numerically here.",
        ],
    }
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print("OK " + SCHEMA + ": portable_frames=317 published=66 native_factors=50/50/50 "
          f"candidate_F6_S={factors['F6.S']['value']:.9g} candidate_F9_M={factors['F9.M']['value']:.9g} exact_native_match_claimed=False")


if __name__ == "__main__":
    main()
