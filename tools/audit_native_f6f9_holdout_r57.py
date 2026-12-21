"""Read-only held-out audit of native normalized F6/F9 aggregation, R57.

The evidence is one additional vendor-engine capture driven by a synthetic
ffmpeg testsrc2 AVI.  This is diagnostic research, not the portable measurement
path.  The frozen R55 leaf always uses fourteen trailing samples (4 + 10);
that fixed partition is tested on this independent capture as well as a
different partition inferred only after examining the held-out output.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import re
import struct
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ARCHIVE = ROOT / "analysis" / "native_f6f9_holdout_r57"
SCHEMA = "vibra.native-f6f9-holdout-audit-r57/v1"

EVIDENCE_PINS = {
    "stimulus.avi": (17300938, "da775a01ee9becb6a6b5f7fd5b709baf27eac290a972ddc6463ecd0da75eddd8"),
    "capture.json": (1522, "95fc2eaae08bb4086c66f6334e0f5a21d50d29732921895068c3a543e320e28d"),
    "native_M.xml": (715123, "e0a7703676c3777071a1a3559441d5ecec00620793b355db3f000ac066d00478"),
    "native_hist_h_callback_stream.txt": (104508, "8a18ba9e8dbe1181194283a549dcca1e2f8d68ac63493cd3009ae02823188052"),
    "native_values_fast.tsv": (2974800, "922a7e4113ddb7cc80102bf3e88ce2878cd104a249c2747552ad14c58ca48d32"),
    "probe.log": (15555, "a113f45beb80449d1db12ca0a5ab56be4e08a3fa8852319d8b2e3f9802328a5d"),
    "native_fast_values_probe.cpp": (13102, "3fa053f9ad9b960391825c2caa206803d0497b0e38e270001cf3acfea031d415"),
}
VENDOR_PINS = {
    "Vibraimage_SDK/run/ViEngine.dll": (5109760, "5b58bde149b27d0d48acae17304d8cd98d67d09cbea929e8b81b6635c3de977f"),
    "Vibraimage_SDK/run/ViEngineEx.dll": (1686016, "5ed4aec728c0c660eaedd674c235ff34ec1e81192bcb916c752098944deca8ba"),
    "Vibraimage_SDK/run/ViEngineExAPI.dll": (192512, "c9610dfc99ae6aea15724f54cbf19d82be9ad4c364b449f4ea5dbc23d2f1bba4"),
    "Vibraimage_SDK/lib/ViEngineExAPI.lib": (15382, "f11d7e60c742a074261a3f9007fddc94a4c45af0659a9d5033e1a8e3a0bb9188"),
    "report_video/sxt_640x480.avi": (45766482, "8e38a77b3384bebe977da6f0c19941d85eaca9a94fff1551bc68cc52343fbe22"),
}
TARGETS = ((191, 0), (192, 0), (193, 0), (194, 0),
           (10009, 191), (10009, 192), (10009, 193), (10009, 194))
GROUPS = ("M", "M1", "M2")
FACTOR_IDS = {"F6": "VI_VAR_STAT_RES_F6", "F9": "VI_VAR_STAT_RES_F9"}
FIELDS = ("M", "S", "Vi")
HEADER = "poll\tms\tid\tsub_id\tbits\tf32\ttime\tprogress\tnframe\tready"


def _sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _f32(value: float) -> float:
    return struct.unpack("<f", struct.pack("<f", value))[0]


def _bits(value: float) -> int:
    return struct.unpack("<I", struct.pack("<f", value))[0]


def _value(bits: int) -> float:
    return struct.unpack("<f", struct.pack("<I", bits))[0]


def _hexbits(value: float) -> str:
    return f"0x{_bits(value):08x}"


def _check_file(path: Path, expected: tuple[int, str]) -> bytes:
    data = path.read_bytes()
    if len(data) != expected[0] or _sha(data) != expected[1]:
        raise ValueError(f"frozen file changed: {path.name}")
    return data


def _median_f32(values: list[float]) -> float:
    ordered = sorted(values)
    n = len(ordered)
    if not n:
        raise ValueError("empty median input")
    return _f32(ordered[n // 2] if n % 2 else (ordered[n // 2 - 1] + ordered[n // 2]) / 2.0)


def _population_sd_f32(values: list[float]) -> float:
    n = len(values)
    if not n:
        raise ValueError("empty dispersion input")
    mean = math.fsum(values) / n
    return _f32(math.sqrt(math.fsum((x - mean) ** 2 for x in values) / n))


def _statistics(f6: list[float], f9: list[float]) -> dict[str, dict[str, float]]:
    """The arithmetic observed in R54/R55, with caller-selected sample sets."""
    if not f6 or len(f6) != len(f9):
        raise ValueError("paired nonempty F6/F9 samples required")
    m6 = _median_f32(f6)
    s6 = _population_sd_f32(f6)
    m9 = _f32(10.0 * s6)
    if m6 == 0.0 or m9 == 0.0:
        raise ValueError("zero denominator in normalized statistic")
    return {
        "F6": {"M": m6, "S": s6, "Vi": _f32(s6 / m6)},
        "F9": {"M": m9, "S": _population_sd_f32(f9), "Vi": _f32(_population_sd_f32(f9) / m9)},
    }


def _render_table(table: dict[str, dict[str, dict[str, float]]]) -> dict:
    return {
        group: {
            factor: {
                field: {"float": value, "bits": _hexbits(value)}
                for field, value in fields.items()
            }
            for factor, fields in factors.items()
        }
        for group, factors in table.items()
    }


def _compare(predicted: dict, native: dict) -> tuple[int, list[str]]:
    mismatches = [
        f"{group}/{factor}/{field}"
        for group in GROUPS
        for factor in ("F6", "F9")
        for field in FIELDS
        if _bits(predicted[group][factor][field]) != _bits(native[group][factor][field])
    ]
    return 18 - len(mismatches), mismatches


def _parse_native(path: Path) -> tuple[dict, dict]:
    root = ET.parse(path).getroot()
    if root.tag != "stat":
        raise ValueError("unexpected native M XML root")
    normalized: dict[str, dict[str, dict[str, float]]] = {}
    count = 0
    for group in GROUPS:
        section = root.find(group)
        items = list(section) if section is not None else []
        if len(items) != 50:
            raise ValueError(f"{group}: expected 50 native rows")
        normalized[group] = {}
        for factor, native_id in FACTOR_IDS.items():
            rows = []
            for item in items:
                if item.findtext("id") != native_id:
                    continue
                try:
                    row = {field: _f32(float(item.findtext(field))) for field in FIELDS}
                except (TypeError, ValueError) as exc:
                    raise ValueError(f"{group}/{factor}: malformed numeric triple") from exc
                if not all(math.isfinite(value) and value >= 0.0 for value in row.values()):
                    raise ValueError(f"{group}/{factor}: non-finite or negative triple")
                rows.append(row)
            if len(rows) != 2:
                raise ValueError(f"{group}/{factor}: expected percentage then normalized occurrences")
            # Select by serialized occurrence, not an abs(M)<1 heuristic.  The
            # synthetic percentage F9.M can itself be below one.
            percentage, norm = rows
            for field in FIELDS:
                if _bits(percentage[field]) != _bits(_f32(norm[field] * 100.0)):
                    raise ValueError(f"{group}/{factor}/{field}: percentage/normalized mismatch")
                count += 1
            normalized[group][factor] = norm
    relations = 0
    for group in GROUPS:
        for factor in ("F6", "F9"):
            row = normalized[group][factor]
            if not _bits(row["Vi"]) == _bits(_f32(row["S"] / row["M"])):
                raise ValueError(f"{group}/{factor}: normalized Vi is not binary32(S/M)")
            relations += 1
        if not _bits(normalized[group]["F9"]["M"]) == _bits(_f32(10.0 * normalized[group]["F6"]["S"])):
            raise ValueError(f"{group}: normalized F9.M is not binary32(10*F6.S)")
        relations += 1
    return normalized, {"percentage_companion_fields": count, "normalized_internal_relations": relations}


def _parse_fast(path: Path) -> tuple[list[dict], dict]:
    lines = path.read_text(encoding="utf-8").splitlines()
    if not lines or lines[0] != HEADER or (len(lines) - 1) % len(TARGETS):
        raise ValueError("unexpected scalar TSV header or incomplete wide polls")
    polls = (len(lines) - 1) // len(TARGETS)
    by_poll: list[dict[tuple[int, int], tuple[int, int, float, float, float, int]]] = []
    for index in range(polls):
        row: dict[tuple[int, int], tuple[int, int, float, float, float, int]] = {}
        for line in lines[1 + index * len(TARGETS):1 + (index + 1) * len(TARGETS)]:
            cols = line.split("\t")
            if len(cols) != 10:
                raise ValueError("malformed scalar TSV row")
            try:
                poll, ms, ident, sub, bits = map(int, cols[:5])
                f32_text, time_text, progress_text, nframe_text = cols[5:9]
                ready = int(cols[9])
                fields = tuple(map(float, (f32_text, time_text, progress_text, nframe_text)))
            except ValueError as exc:
                raise ValueError("non-numeric scalar TSV cell") from exc
            key = (ident, sub)
            if poll != index or key not in TARGETS or key in row or not 0 <= bits <= 0xFFFFFFFF:
                raise ValueError("unexpected, duplicate, or out-of-range scalar target")
            if not all(math.isfinite(value) for value in fields) or not math.isfinite(_value(bits)):
                raise ValueError("non-finite scalar reading")
            if _bits(_f32(fields[0])) != bits:
                raise ValueError("printed float and stored binary32 bits differ")
            row[key] = (bits, ms, *fields[1:], ready)
        if set(row) != set(TARGETS):
            raise ValueError("scalar poll lacks an expected target")
        if by_poll and any(row[key][1] < by_poll[-1][key][1] for key in TARGETS):
            raise ValueError("scalar milliseconds decreased")
        by_poll.append(row)
    if by_poll and by_poll[-1][(191, 0)][1] != 32875:
        raise ValueError("unexpected final scalar sample timestamp")
    return by_poll, {
        "polls": polls,
        "rows": (len(lines) - 1),
        "targets_per_poll": len(TARGETS),
        "first_ms": by_poll[0][(191, 0)][1],
        "last_ms": by_poll[-1][(191, 0)][1],
        "max_time": by_poll[-1][(191, 0)][2],
        "ready_at_last_poll": by_poll[-1][(191, 0)][5],
    }


def _extract_raw(by_poll: list[dict]) -> tuple[dict[int, list[float]], dict]:
    raw: dict[int, list[float]] = {}
    counts: dict[str, int] = {}
    for sid, factor, expected in ((191, "F6", 131), (194, "F9", 130)):
        changes: list[int] = []
        for row in by_poll:
            value_bits = row[(sid, 0)][0]
            if not changes or changes[-1] != value_bits:
                changes.append(value_bits)
        if not changes or changes[0] != 0 or any(bits == 0 for bits in changes[1:]):
            raise ValueError(f"{factor}: expected one initial zero followed by nonzero changes")
        if len(changes) - 1 != expected:
            raise ValueError(f"{factor}: unexpected number of direct nonzero changes")
        raw[sid] = [_value(bits) for bits in changes[1:]]
        if not all(math.isfinite(value) and value > 0.0 for value in raw[sid]):
            raise ValueError(f"{factor}: direct changes must be positive finite values")
        counts[factor] = len(raw[sid])
    return raw, counts


def audit(archive: Path = ARCHIVE, *, verify_pins: bool = True) -> dict:
    if verify_pins:
        for name, pin in EVIDENCE_PINS.items():
            _check_file(archive / name, pin)
        for relative, pin in VENDOR_PINS.items():
            _check_file(ROOT / relative, pin)
    capture = json.loads(_check_file(archive / "capture.json", EVIDENCE_PINS["capture.json"]))
    if capture.get("schema") != "vibra.native-f6f9-holdout-r57-capture/v1":
        raise ValueError("unexpected capture metadata schema")
    if capture["stimulus"]["generator"] != "Vibraimage_SDK/run/ffmpeg.exe" or capture["run"]["returncode"] != 0:
        raise ValueError("unexpected capture provenance")
    log = (archive / "probe.log").read_text(encoding="utf-8", errors="strict")
    final = re.search(r"finished polls=(\d+) start=(\d+) pulsed=(\d+) session_started=(\d+) M=(\d+) HIST_H_calls=(\d+) HIST_H_bytes=(\d+) elapsed_ms=(\d+)", log)
    if final is None:
        raise ValueError("probe completion line missing")
    final_values = dict(zip(("polls", "start", "pulsed", "session_started", "M", "HIST_H_calls", "HIST_H_bytes", "elapsed_ms"), map(int, final.groups())))
    if final_values != {"polls": 6147, "start": 1, "pulsed": 1, "session_started": 1, "M": 715123, "HIST_H_calls": 1629, "HIST_H_bytes": 104508, "elapsed_ms": 32875}:
        raise ValueError("unexpected probe completion counters")
    for milestone in ("M_XML retained bytes=715123 lock=1", "base Stop returned"):
        if milestone not in log:
            raise ValueError(f"probe milestone missing: {milestone}")
    native, native_checks = _parse_native(archive / "native_M.xml")
    by_poll, scalar_checks = _parse_fast(archive / "native_values_fast.tsv")
    raw, raw_counts = _extract_raw(by_poll)

    grouped_matches = {}
    for factor, sid in (("F6", 191), ("F9", 194)):
        target = _bits(native["M"][factor]["M"])
        grouped_matches[factor] = {
            "direct_polls_equal_normalized_M": sum(row[(sid, 0)][0] == target for row in by_poll),
            "grouped_10009_polls_equal_normalized_M": sum(row[(10009, sid)][0] == target for row in by_poll),
        }
    if grouped_matches != {"F6": {"direct_polls_equal_normalized_M": 0, "grouped_10009_polls_equal_normalized_M": 67},
                           "F9": {"direct_polls_equal_normalized_M": 0, "grouped_10009_polls_equal_normalized_M": 67}}:
        raise ValueError("unexpected grouped/direct release coincidence counts")

    # Apply the frozen R55 fixed slices to this previously unseen capture.
    f6, f9 = raw[191], raw[194]
    fixed = {
        "M": _statistics(f6[-14:], f9[-14:]),
        "M1": _statistics(f6[-14:-10], f9[-14:-10]),
        "M2": _statistics(f6[-10:], f9[-10:]),
    }
    fixed_matches, fixed_mismatches = _compare(fixed, native)
    if fixed_matches != 0:
        raise ValueError("held-out fixed-R55 comparison changed")

    # The partition observed for this capture: 16 newest, split 8 older + 8 newer.
    partition = {
        "M": _statistics(f6[-16:], f9[-16:]),
        "M1": _statistics(f6[-16:-8], f9[-16:-8]),
        "M2": _statistics(f6[-8:], f9[-8:]),
    }
    partition_matches, partition_mismatches = _compare(partition, native)
    if partition_matches != 18:
        raise ValueError("synthetic held-out partition no longer matches all normalized fields")

    # Record which trailing lengths reproduce each directly comparable native value.
    suffix_hits: dict[str, dict[str, list[int]]] = {}
    for group in GROUPS:
        suffix_hits[group] = {"F6.M": [], "F6.S": [], "F9.S": []}
        for length in range(1, min(len(f6), len(f9)) + 1):
            a, b = f6[-length:], f9[-length:]
            if _bits(_median_f32(a)) == _bits(native[group]["F6"]["M"]):
                suffix_hits[group]["F6.M"].append(length)
            if _bits(_population_sd_f32(a)) == _bits(native[group]["F6"]["S"]):
                suffix_hits[group]["F6.S"].append(length)
            if _bits(_population_sd_f32(b)) == _bits(native[group]["F9"]["S"]):
                suffix_hits[group]["F9.S"].append(length)
    if suffix_hits != {"M": {"F6.M": [16], "F6.S": [16], "F9.S": [16]},
                       "M1": {"F6.M": [], "F6.S": [], "F9.S": []},
                       "M2": {"F6.M": [4, 8], "F6.S": [8], "F9.S": [8]}}:
        raise ValueError("unexpected trailing-window exact lengths")

    return {
        "schema": SCHEMA,
        "verification": {
            "frozen_evidence_bytes_match": True,
            "vendor_bytes_match": True,
            "capture_stimulus_sha256": capture["stimulus"]["sha256"],
            "native_xml_and_hist_present": (archive / "native_M.xml").stat().st_size > 0 and (archive / "native_hist_h_callback_stream.txt").stat().st_size > 0,
            "hist_stream_used_by_f6f9_analysis": False,
        },
        "probe": {"completion": final_values, "dialogs_dismissed_by_runner": 6, "wall_ms_by_runner": 33504},
        "native": {"normalized_triples": _render_table(native), **native_checks},
        "scalar_capture": {**scalar_checks, "nonzero_direct_change_counts": raw_counts, "normalized_M_equality": grouped_matches},
        "r55_fixed_partition": {
            "windows_from_end_of_each_raw_stream": {"M": {"first": 14, "count": 14}, "M1": {"first": 4, "count": 4}, "M2": {"first": 4, "count": 10}},
            "matches": fixed_matches, "total": 18, "mismatched_fields": fixed_mismatches,
            "predicted_normalized_triples": _render_table(fixed),
        },
        "holdout_observed_partition": {
            "windows_from_end_of_each_raw_stream": {"M": {"first": 8, "count": 16}, "M1": {"first": 8, "count": 8}, "M2": {"first": 0, "count": 8}},
            "matches": partition_matches, "total": 18, "mismatched_fields": partition_mismatches,
            "predicted_normalized_triples": _render_table(partition),
        },
        "trailing_length_exact_hits": suffix_hits,
        "limits": [
            "One additional synthetic stimulus and one run; this is an empirical held-out comparison, not proof of the vendor's internal algorithm.",
            "The fixed 14-sample R55 partition did not reproduce this run; the matching 16-sample 8+8 partition was selected after inspecting this capture.",
            "GetVarF1 polling reports observed scalar values; equal consecutive bits are collapsed and do not expose an update event bus.",
            "The portable production pipeline, raw image-to-F6/F9 upstream, and histH count production remain unimplemented; acceptance remains 0/2.",
        ],
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--archive", type=Path, default=ARCHIVE)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args(argv)
    try:
        result = audit(args.archive.resolve())
        text = json.dumps(result, ensure_ascii=False, indent=2, sort_keys=True) + "\n"
        if args.output:
            args.output.write_text(text, encoding="utf-8", newline="\n")
        digest = _sha(text.encode("utf-8"))
        print(f"OK {SCHEMA}: polls={result['scalar_capture']['polls']} raw_F6={result['scalar_capture']['nonzero_direct_change_counts']['F6']} raw_F9={result['scalar_capture']['nonzero_direct_change_counts']['F9']} fixed_r55={result['r55_fixed_partition']['matches']}/18 holdout_partition={result['holdout_observed_partition']['matches']}/18 json_sha256={digest}")
        return 0
    except (OSError, ValueError, KeyError, TypeError, ET.ParseError, json.JSONDecodeError) as exc:
        print(f"FAIL {SCHEMA}: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
