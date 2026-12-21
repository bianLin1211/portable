#!/usr/bin/env python3
"""Audit captured native GetStatHist snapshots; never loads the vendor DLL."""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import struct
from pathlib import Path


SCHEMA = "vibra.native-report-live-probe-capture/v1"
IDS = (122, 123, 135, 136)
HEADER = re.compile(r"^n=(-?\d+) id=(\d+) rc=(-?\d+) fps=([^ ]+)(.*)$")


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def read_capture(path: Path):
    lines = path.read_text(encoding="utf-8").splitlines()
    parsed = []
    for number, line in enumerate(lines, 1):
        match = HEADER.fullmatch(line)
        if not match:
            raise ValueError(f"{path}:{number}: malformed capture line")
        n, ident, rc = map(int, match.group(1, 2, 3))
        fps = float(match.group(4))
        counts = [0] * 256
        seen = set()
        for token in match.group(5).split():
            bin_text, value_text = token.split(":", 1)
            bin_index, value = int(bin_text), int(value_text)
            if not 0 <= bin_index < 256 or value <= 0 or bin_index in seen:
                raise ValueError(f"{path}:{number}: invalid sparse entry {token}")
            counts[bin_index] = value
            seen.add(bin_index)
        parsed.append(
            {"n": n, "id": ident, "rc": rc, "fps": fps, "counts": counts}
        )
    if set(row["id"] for row in parsed) != set(IDS):
        raise ValueError(f"{path}: missing one of the four observed IDs")
    return lines, parsed


def nonzero_summary(counts):
    nonzero = [(index, value) for index, value in enumerate(counts) if value]
    if not nonzero:
        return {
            "nonzero_bins": 0,
            "total_count": 0,
            "peak_count": None,
            "peak_bin": None,
            "first_nonzero_bin": None,
            "last_nonzero_bin": None,
            "vector_sha256": hashlib.sha256(struct.pack("<256I", *counts)).hexdigest(),
        }
    peak_bin, peak_count = max(nonzero, key=lambda pair: pair[1])
    return {
        "nonzero_bins": len(nonzero),
        "total_count": sum(counts),
        "peak_count": peak_count,
        "peak_bin": peak_bin,
        "first_nonzero_bin": nonzero[0][0],
        "last_nonzero_bin": nonzero[-1][0],
        "vector_sha256": hashlib.sha256(struct.pack("<256I", *counts)).hexdigest(),
    }


def capture_summary(lines, parsed):
    by_id = {ident: [] for ident in IDS}
    for row in parsed:
        by_id[row["id"]].append(row)
    summarized = {}
    for ident in IDS:
        rows = by_id[ident]
        by_n = {}
        duplicate_count = 0
        for row in rows:
            n = row["n"]
            if n in by_n:
                duplicate_count += 1
                if by_n[n] != row:
                    raise ValueError(f"ID {ident} n={n}: conflicting duplicate")
            else:
                by_n[n] = row
        frames = []
        for n in sorted(by_n):
            row = by_n[n]
            item = {"n": n, "rc": row["rc"], "fps": row["fps"]}
            item.update(nonzero_summary(row["counts"]))
            frames.append(item)
        summarized[str(ident)] = {
            "raw_lines": len(rows),
            "duplicate_identical_observations": duplicate_count,
            "first_recorded_rc": rows[0]["rc"],
            "nonzero_snapshots": [n for n, row in sorted(by_n.items()) if any(row["counts"])],
            "frames": frames,
        }
    return by_id, summarized


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--run-a", required=True, type=Path)
    parser.add_argument("--run-b", required=True, type=Path)
    parser.add_argument("--dump-a", required=True, type=Path)
    parser.add_argument("--reference", required=True, type=Path)
    parser.add_argument("--dll", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()

    lines_a, parsed_a = read_capture(args.run_a)
    lines_b, parsed_b = read_capture(args.run_b)
    by_id_a, summary_a = capture_summary(lines_a, parsed_a)
    by_id_b, summary_b = capture_summary(lines_b, parsed_b)
    snap_a = {ident: {row["n"]: row for row in rows} for ident, rows in by_id_a.items()}
    snap_b = {ident: {row["n"]: row for row in rows} for ident, rows in by_id_b.items()}
    target = 30

    dump = json.loads(args.dump_a.read_text(encoding="utf-8-sig"))
    if dump.get("target_frame") != target:
        raise ValueError("dump target_frame is not 30")
    dump_hist = {row["id"]: row for row in dump["histograms"]}
    checks = {}
    for ident in IDS:
        observed = snap_a[ident][target]
        captured = dump_hist[ident]
        values = [int(value) for value in captured["raw_values"]]
        checks[str(ident)] = {
            "dump_raw_rc": captured["raw_rc"],
            "dump_raw_fps": captured["raw_fps"],
            "equals_callback_snapshot_n30": (
                len(values) == 256
                and values == observed["counts"]
                and captured["raw_rc"] == observed["rc"]
                and captured["raw_fps"] == observed["fps"]
            ),
            **nonzero_summary(values),
        }
    if not all(item["equals_callback_snapshot_n30"] for item in checks.values()):
        raise ValueError("original dump does not match callback snapshot")

    reference = json.loads(args.reference.read_text(encoding="utf-8-sig"))
    ref_hist = {row["id"]: row for row in reference["histograms"]}
    ref_comparison = {}
    for ident in IDS:
        values = [int(value) for value in ref_hist[ident]["raw_values"]]
        our_values = snap_a[ident][target]["counts"]
        ref_comparison[str(ident)] = {
            "reference_target_frame": reference["target_frame"],
            "reference_raw_rc": ref_hist[ident]["raw_rc"],
            "reference_raw_fps": ref_hist[ident]["raw_fps"],
            **nonzero_summary(values),
            "equals_capture_a_n30": values == our_values,
        }

    cross_run = {}
    for ident in IDS:
        common = sorted(set(snap_a[ident]) & set(snap_b[ident]))
        equal = [n for n in common if snap_a[ident][n] == snap_b[ident][n]]
        first_different = next((n for n in common if snap_a[ident][n] != snap_b[ident][n]), None)
        cross_run[str(ident)] = {
            "common_n_count": len(common),
            "equal_n_count": len(equal),
            "first_different_n": first_different,
            "different_n_count": len(common) - len(equal),
        }

    evidence = {
        "schema": SCHEMA,
        "scope": "Windows-only read-only observation of the shipped native GetStatHist integer exposure during real-time video feeding. Scratch instrumentation is not the portable production backend.",
        "native_dll": {"sha256": sha256(args.dll), "bytes": args.dll.stat().st_size},
        "inputs": {
            "run_a_log_sha256": sha256(args.run_a),
            "run_b_log_sha256": sha256(args.run_b),
            "dump_a_sha256": sha256(args.dump_a),
            "reference_sha256": sha256(args.reference),
        },
        "capture_protocol": {
            "fixture": "30 sorted 640x480 BGR frames from unified/probe/frames, cycled",
            "feed_period_ms": 100,
            "run_a": "Scratch copy of ViProbe.cpp; probe.log/output paths redirected to scratch; four callback GetStatHist calls appended before the original target-30 dump; break after target-30 and _Exit(0).",
            "run_b": "Same capture plus a final eng->Stop(true); feed loop continued to its 120-iteration limit; process returned normally. No report files were produced in the isolated working directory.",
            "dll_loaded_from_original_run_directory_read_only": True,
            "vendor_dll_or_samples_modified": False,
        },
        "run_a": {"raw_lines": len(lines_a), "by_id": summary_a},
        "run_b": {"raw_lines": len(lines_b), "by_id": summary_b},
        "dump_cross_check": {
            "target_frame": target,
            "schedule_fps": dump.get("schedule_fps"),
            "ids": checks,
        },
        "pinned_reference_comparison": ref_comparison,
        "cross_run_comparison": cross_run,
        "target_observations_a_n30": {
            str(ident): snap_a[ident][target]["counts"] for ident in IDS
        },
        "target_observations_b_n30": {
            str(ident): snap_b[ident][target]["counts"] for ident in IDS
        },
        "last_observations_b": {
            str(ident): {"n": max(snap_b[ident]), "counts": snap_b[ident][max(snap_b[ident])]["counts"]}
            for ident in IDS
        },
        "observations": [
            "In capture A every observed integer vector at n=30 exactly equals the raw_values array in the same process's original target dump, including rc and fps.",
            "Within each capture, nonzero raw snapshots evolve from n=5; totals are not monotone, so these observations are not a simple accumulated sum of all prior snapshots.",
            "Capture A and B agree only on early snapshots under the same instrumentation; they differ from the first unequal n shown above. Instrumentation overhead and scheduling are possible contributors and are not separated by this experiment.",
            "Capture A's n=30 raw vectors also differ from the previously pinned reference dump. Therefore raw values are not a stable deterministic byte-for-byte fixture across these runs.",
        ],
        "limits": [
            "This does not show the integer vectors equal the final native _histH.xml counts or the XML report accumulation window.",
            "rc is reported as returned; its exact units and lifetime are not established here.",
            "GetStatHist was called from the NFRAME callback four times per notification; read-only intent does not rule out scheduling perturbation.",
            "eng->Stop(true) returned after normal feeding but did not create an XML report in the scratch cwd; no conclusion about other report-generation entrypoints is drawn.",
            "No production backend, web page or API was changed or accepted as producing native XML from this experiment.",
        ],
    }
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(evidence, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(
        "OK", SCHEMA, "ids", len(IDS), "run_a_lines", len(lines_a), "run_b_lines", len(lines_b),
        "dump_exact", all(item["equals_callback_snapshot_n30"] for item in checks.values()),
        "reference_exact", sum(item["equals_capture_a_n30"] for item in ref_comparison.values()),
    )


if __name__ == "__main__":
    main()
