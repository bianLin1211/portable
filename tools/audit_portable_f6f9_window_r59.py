#!/usr/bin/env python3
"""Read-only R59 evaluation of the portable offline F6/F9 window candidate.

This runs the already-built C++ R58 aggregation leaf on values printed by the
portable offline driver for the same synthetic stimulus used for native R58.
It is a diagnostic comparison, not a production integration or XML emitter.
"""
from __future__ import annotations

import argparse
import csv
import hashlib
import json
import math
import struct
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OWN = "analysis/native_f6f9_time_windows_r59/portable_offline_r58.tsv"
NATIVE = "analysis/native_f6f9_time_windows_r58/cpp_comparison.json"
VALIDATOR = "portable/build/Release/validate_f6f9_timed_statistics.exe"
OFFLINE = "portable/build/Release/vibra_offline_metrics.exe"
PINS = {
    OWN: (141355, "f8f169459a7692e4e8ba3449a3feff1537e3928560afb8c5107e62568baef3c0"),
    NATIVE: (9066, "fa5205c4f40f7b28c6c19476562ae633704f11152f952f41a0094631a601ddd1"),
    VALIDATOR: (35328, "9a697fb2f69220c0e23ff3a44285bc478de9df4b57ac49c963e2168c5cdbdcef"),
    OFFLINE: (67072, "7f86c4704edf16e596822a761a4af2177eeae8f369a77434617d6abfa874afaa"),
}
SCHEMA = "vibra.portable-f6f9-window-evaluation-r59/v1"
GROUPS = ("M", "M1", "M2")
FACTORS = ("F6", "F9")
METRICS = ("M", "S", "Vi")


def sha256(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def verify_pin(path: Path, expected: tuple[int, str]) -> None:
    if not path.is_file() or path.stat().st_size != expected[0] or sha256(path) != expected[1]:
        raise ValueError(f"pinned file changed: {path}")


def f32(value: float) -> float:
    return struct.unpack("<f", struct.pack("<f", value))[0]


def key(group: str, factor: str, metric: str) -> str:
    return f"{group}/{factor}/{metric}"


def evaluate(root: Path = ROOT, run_validator: bool = True, check_pins: bool = True) -> dict:
    paths = {name: root / name for name in PINS}
    if check_pins:
        for name, expected in PINS.items():
            verify_pin(paths[name], expected)
    with paths[OWN].open("r", encoding="utf-8", newline="") as source:
        rows = list(csv.DictReader(source, delimiter="\t"))
    if len(rows) != 720 or [int(row["frame"]) for row in rows] != list(range(720)):
        raise ValueError("portable offline row identity changed")
    expected_fields = {
        "frame", "time_s", "period_published", "f6", "f9",
    }
    if not expected_fields.issubset(rows[0]):
        raise ValueError("portable TSV header lacks required columns")
    streams: dict[str, list[tuple[str, int, float]]] = {"f6": [], "f9": []}
    leading_zeros = {"f6": 0, "f9": 0}
    for row in rows:
        if row["period_published"] not in ("0", "1"):
            raise ValueError("invalid publication flag")
        if row["period_published"] == "0":
            continue
        time_text = row["time_s"]
        time_value = float(time_text)
        if not math.isfinite(time_value) or time_value <= 0:
            raise ValueError("invalid published timestamp")
        for name, factor in (("f6", "f6"), ("f9", "f9")):
            value_text = row[factor]
            value = float(value_text)
            if not math.isfinite(value) or value < 0:
                raise ValueError("invalid published raw value")
            if value == 0:
                if streams[name]:
                    raise ValueError("zero raw value after positive sample")
                leading_zeros[name] += 1
                continue
            word = struct.unpack("<I", struct.pack("<f", value))[0]
            if not word or word & 0x7f800000 == 0x7f800000:
                raise ValueError("raw value is not finite binary32")
            streams[name].append((time_text, word, value))
    if len(streams["f6"]) != 329 or len(streams["f9"]) != 328 or leading_zeros != {"f6": 0, "f9": 1}:
        raise ValueError("published positive raw sample counts changed")
    selected = {}
    for name in ("f6", "f9"):
        times = [float(item[0]) for item in streams[name]]
        selected[name] = [(text, word, value) for text, word, value in streams[name]
                          if 15.0 < float(text) <= 17.0]
        if any(a >= b for a, b in zip(times, times[1:])):
            raise ValueError("published timestamps are not strictly increasing")
    if len(selected["f6"]) != 28 or len(selected["f9"]) != 28:
        raise ValueError("selected raw sample counts changed")
    counts = {"M": 28, "M1": 14, "M2": 14}
    windows = {"begin_seconds": 15.0, "split_seconds": 16.0, "end_seconds": 17.0}
    for name in ("f6", "f9"):
        for group, lo, hi in (("M", 15.0, 17.0), ("M1", 15.0, 16.0), ("M2", 16.0, 17.0)):
            count = sum(lo < float(item[0]) <= hi for item in streams[name])
            if count != counts[group]:
                raise ValueError("raw sample count changed within a window")
    candidate_bits = None
    if run_validator:
        lines = ["1", "28 28 15 16 17"]
        for name in ("f6", "f9"):
            lines.extend(f"{text} {word:x}" for text, word, _ in selected[name])
        completed = subprocess.run(
            [str(paths[VALIDATOR]), "--stdin-timed-bits"],
            input="\n".join(lines) + "\n", text=True, capture_output=True,
            encoding="ascii", errors="strict", timeout=10, check=False,
        )
        if completed.returncode != 0 or completed.stderr.strip() != "cases=1":
            raise ValueError(f"C++ validator failed: {completed.returncode} {completed.stderr!r}")
        output = completed.stdout.splitlines()
        if len(output) != 18 or any(len(text) != 8 or any(c not in "0123456789abcdef" for c in text)
                                   for text in output):
            raise ValueError("unexpected C++ validator output")
        candidate_bits = {key(g, f, m): f"0x{output[i * 6 + j * 3 + k]}"
                          for i, g in enumerate(GROUPS) for j, f in enumerate(FACTORS)
                          for k, m in enumerate(METRICS)}
    native = json.loads(paths[NATIVE].read_text(encoding="utf-8"))
    run = native["runs"]["R58"]
    flattened_expected = {key(g, f, m): run["native_normalized_bits"][g][f][m]
                          for g in GROUPS for f in FACTORS for m in METRICS}
    if run["cpp_bits"] != flattened_expected or run["cpp_matches"] != 18:
        raise ValueError("saved native R58 reference is inconsistent")
    report = {
        "schema": SCHEMA,
        "source": {
            "portable_offline_tsv": OWN, "portable_offline_tsv_sha256": PINS[OWN][1],
            "native_cpp_comparison": NATIVE, "native_cpp_comparison_sha256": PINS[NATIVE][1],
            "validator_executable_sha256": PINS[VALIDATOR][1],
            "offline_executable_sha256": PINS[OFFLINE][1],
        },
        "inputs": {
            "portable_frames": 720, "published_f6_rows": 329, "published_f9_rows": 329,
            "positive_f6_samples": 329, "positive_f9_samples": 328,
            "leading_zero_f9_samples_dropped": 1, "leading_zero_f6_samples_dropped": 0,
            "windows_are_half_open_right_closed": True,
            "window_seconds": windows, "selected_raw_counts": counts,
            "raw_f6_stream": "published portable f6 rows", "raw_f9_stream": "published portable f9 rows",
            "timestamps": "printed portable uniform synthetic time_s",
        },
        "scope": {
            "same_synthetic_stimulus_named_r58": True,
            "same_process_or_capture_session": False,
            "native_window_observed_end_seconds": 17.0,
            "portable_run_full_duration_seconds": 24.0,
            "portable_modifies_offline_driver_or_live_bridge": False,
            "production_integration_complete": False,
            "native_compatible": False,
            "reason": "Diagnostic evaluation only; portable raw f6/f9 are not established as native GetVarF1 raw F6/F9.",
        },
    }
    if candidate_bits is not None:
        comparisons = {}
        mismatches = []
        matches = 0
        for k in flattened_expected:
            actual, expected = candidate_bits[k], flattened_expected[k]
            actual_int, expected_int = int(actual, 16), int(expected, 16)
            ok = actual == expected
            matches += int(ok)
            if not ok:
                mismatches.append(k)
            comparisons[k] = {
                "portable_candidate": actual,
                "portable_candidate_float": struct.unpack(">f", bytes.fromhex(actual[2:]))[0],
                "native_reference": expected,
                "native_reference_float": struct.unpack(">f", bytes.fromhex(expected[2:]))[0],
                "exact_binary32_equal": ok,
                "candidate_minus_native_unsigned_bits": actual_int - expected_int,
            }
        report["candidate"] = {"produced_by_cpp_leaf": True, "flattened_bits": candidate_bits}
        report["comparison"] = {
            "exact_matches": matches, "total": len(comparisons), "mismatches": mismatches,
            "all_exact": matches == len(comparisons), "fields": comparisons,
        }
        if matches != 0 or len(mismatches) != 18:
            raise ValueError("unexpected R59 pinned comparison result changed")
    return report


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    result = evaluate()
    encoded = json.dumps(result, ensure_ascii=False, indent=2, sort_keys=True) + "\n"
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(encoded, encoding="utf-8", newline="\n")
    comparison = result["comparison"]
    print("OK vibra.portable-f6f9-window-evaluation-r59/v1:"
          f" selected_each=28 exact_matches={comparison['exact_matches']}/{comparison['total']}"
          f" native_compatible={str(result['scope']['native_compatible']).lower()}"
          f" json_sha256={hashlib.sha256(encoded.encode('utf-8')).hexdigest()}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
