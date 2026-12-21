#!/usr/bin/env python3
"""Read-only audit of R66 native AVX-return and direct-scalar captures.

This module analyzes archived diagnostic bytes only. It does not load or patch
the vendor library, run a video decoder, or produce production artifacts.
"""
from __future__ import annotations

import argparse
import csv
import hashlib
import json
import math
import struct
import sys
import xml.etree.ElementTree as ET
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[2]
ARCHIVE = ROOT / "analysis" / "native_avx_return_trace_r66"
SCHEMA = "vibra.native-avx-return-trace-audit-r66/v1"


class AuditError(ValueError):
    pass


def _require(condition: bool, message: str) -> None:
    if not condition:
        raise AuditError(message)


def _sha(raw: bytes) -> str:
    return hashlib.sha256(raw).hexdigest()


def _f32(bits: int) -> float:
    return struct.unpack("<f", struct.pack("<I", bits))[0]


def _bits(value: float) -> int:
    return struct.unpack("<I", struct.pack("<f", value))[0]


def _narrow(value: float) -> float:
    return _f32(_bits(value))


def _hex(bits: int) -> str:
    return f"0x{bits:08x}"


# size, SHA-256. Archive paths are relative to ARCHIVE; vendor paths to ROOT.
FILE_PINS = {
    "native_avx_return_probe.cpp": (21895, "3982ccba996b8baa7a7a2ef3f367a820e44d3a25ccaf7c0840a9e889687300a2"),
    "native_avx_selector_probe.cpp": (22541, "752f84b2a52c19485f068bcf03e7405df42b64cdadf5b6aee6b48459a4f6259c"),
    "run_a/avx_return_trace.tsv": (104984, "f7f4128c7361bcdfa17cd8317958b035ce09cdfde195a82e948eaa62048244b6"),
    "run_a/native_hist_h_callback_stream.txt": (101180, "375b46642642182f7baeb11e61a38eec0d0865832b57356612bdd43d1c0a9eff"),
    "run_a/native_M.xml": (715411, "b5e6a255e4798f0f7b8dd50e947ae4ec31c6254cce3126a589d82e44ced1d81e"),
    "run_a/native_values.tsv": (3003969, "88871f31426dfe706dbcfff50f8be5741a38a4bd371de528b13b4ef90d6140db"),
    "run_a/native_var_events.csv": (65995, "6ded648f608f77ae5188aeec5be88029f89e9feba68dff0dce44198e7a700cde"),
    "run_a/probe.log": (38359, "fc9345caddb579c0916aad79356f1b62c29f0fffc159db963e901f831f0d12de"),
    "run_b/avx_return_trace.tsv": (183283, "8fae1263c7cdb6690030f1e9b0293199f64909b92df15f4d792bab9c1f23e631"),
    "run_b/native_hist_h_callback_stream.txt": (100883, "65ca3dad0cd770286e28475bb03e93bffa702ac6bc1b1b03b0ea595fa8ec2798"),
    "run_b/native_M.xml": (714815, "02c31fb2862da1c97ffe7788d6c87b24794dc305ecbd6b2a72574208bf76c02d"),
    "run_b/native_values.tsv": (3006917, "08707bef341209d1eb4f79aacde52f5f0b5e03e1c73d60ec7dde09c29d57da62"),
    "run_b/native_var_events.csv": (65995, "fbb56dc9e3ee4e19011254850dc669c53d9957c4979d58693d5b88311c9e9357"),
    "run_b/probe.log": (38398, "85f56f079f1d8f796733c0495be5c4aca08323226309f9a7ccf7e55f7cfc3d1f"),
}
VENDOR_PINS = {
    # The trace log records this AVX module at the patched base; pin it explicitly.
    "Vibraimage_SDK/run/ViEngineAVX.dll": (5110784, "29bbebf414c56d54c11b834ad9cee6aef227614476c13feb9fb6cfa060887d5f"),
    "Vibraimage_SDK/run/ViEngine.dll": (5109760, "5b58bde149b27d0d48acae17304d8cd98d67d09cbea929e8b81b6635c3de977f"),
    "Vibraimage_SDK/run/ViEngineEx.dll": (1686016, "5ed4aec728c0c660eaedd674c235ff34ec1e81192bcb916c752098944deca8ba"),
    "Vibraimage_SDK/run/ViEngineExAPI.dll": (192512, "c9610dfc99ae6aea15724f54cbf19d82be9ad4c364b449f4ea5dbc23d2f1bba4"),
    "Vibraimage_SDK/lib/ViEngineExAPI.lib": (15382, "f11d7e60c742a074261a3f9007fddc94a4c45af0659a9d5033e1a8e3a0bb9188"),
    "Vibraimage_SDK/run/ffmpeg.exe": (68689920, "d31ebba89cb8769ee3b4de88c17d06fef6a00d818ff464e72740d4e7f0584aa7"),
    "analysis/native_f6f9_time_windows_r58/stimulus.avi": (9364974, "88d46c015d0049d4b221940ca59a439faeafbed1e72d81b53bfe216d4b2d905f"),
}


def _check_pin(root: Path, rel: str, expected: tuple[int, str]) -> dict[str, Any]:
    path = root / rel
    try:
        raw = path.read_bytes()
    except OSError as exc:
        raise AuditError(f"cannot read pinned file {rel}: {exc}") from exc
    size, digest = len(raw), _sha(raw)
    _require((size, digest) == expected, f"pin mismatch: {rel}")
    return {"bytes": size, "sha256": digest, "ok": True}


def _verify_pins(root: Path, archive: Path) -> dict[str, Any]:
    return {
        "archive": {rel: _check_pin(archive, rel, pin) for rel, pin in FILE_PINS.items()},
        "vendor_and_stimulus": {rel: _check_pin(root, rel, pin) for rel, pin in VENDOR_PINS.items()},
    }


def _parse_trace(path: Path, with_context: bool) -> dict[str, Any]:
    header = ["sequence", "qpc", "kind", "bits", "f32", "tid"]
    if with_context:
        header += ["rcx", "rdx", "r9", "selector_at_rdx_20"]
    with path.open("r", encoding="ascii", newline="") as stream:
        reader = csv.DictReader(stream, delimiter="\t")
        _require(reader.fieldnames == header, f"trace header mismatch: {path.name}")
        raw_rows = list(reader)
    _require(len(raw_rows) == 2036, "trace row count changed")
    rows: list[dict[str, Any]] = []
    for index, raw in enumerate(raw_rows):
        try:
            row: dict[str, Any] = {
                "sequence": int(raw["sequence"]),
                "qpc": int(raw["qpc"]),
                "kind": int(raw["kind"]),
                "bits": int(raw["bits"]),
                "tid": int(raw["tid"]),
            }
        except (TypeError, ValueError) as exc:
            raise AuditError(f"bad integer in trace row {index}") from exc
        _require(row["sequence"] == index, "trace sequence not contiguous")
        _require(row["tid"] > 0, "bad trace thread id")
        _require(0 <= row["bits"] <= 0xFFFFFFFF, "trace bits out of range")
        _require(row["kind"] == (0 if index % 2 == 0 else 1 if row["bits"] == 0 else 2),
                 f"trace entry/return kind mismatch at row {index}")
        if with_context:
            try:
                row["rcx"] = int(raw["rcx"])
                row["rdx"] = int(raw["rdx"])
                row["r9"] = int(raw["r9"])
                row["selector"] = int(raw["selector_at_rdx_20"])
            except (TypeError, ValueError) as exc:
                raise AuditError(f"bad context in trace row {index}") from exc
        try:
            printed = float(raw["f32"])
        except ValueError as exc:
            raise AuditError(f"bad decimal in trace row {index}") from exc
        _require(math.isfinite(printed) and _bits(printed) == row["bits"],
                 f"trace decimal does not match binary32 at row {index}")
        rows.append(row)
    entries, returns = rows[0::2], rows[1::2]
    _require(len(entries) == len(returns) == 1018, "trace call count changed")
    _require(len({row["tid"] for row in rows}) == 1, "multiple trace threads")
    for ordinal, (entry, ret) in enumerate(zip(entries, returns)):
        _require(entry["qpc"] < ret["qpc"], f"non-advancing return qpc at call {ordinal}")
        if ordinal + 1 < len(entries):
            _require(ret["qpc"] < entries[ordinal + 1]["qpc"],
                     f"non-advancing next entry qpc at call {ordinal}")
    kinds = [sum(1 for row in returns if row["kind"] == kind) for kind in (1, 2)]
    _require(kinds == [30, 988], "zero/nonzero return counts changed")
    nonzero_bits = [row["bits"] for row in returns if row["bits"]]
    result: dict[str, Any] = {
        "trace_rows": len(rows),
        "calls": len(entries),
        "entry_kind0": len(entries),
        "zero_return_kind1": kinds[0],
        "nonzero_return_kind2": kinds[1],
        "one_thread": True,
        "qpc_strictly_advances_within_and_across_calls": True,
        "nonzero_return_unique_bits": len(set(nonzero_bits)),
        "_entries": entries,
        "_returns": returns,
        "_nonzero_return_set": set(nonzero_bits),
    }
    if with_context:
        _require(len({entry["rcx"] for entry in entries}) == 1, "entry rcx not constant")
        _require({entry["r9"] for entry in entries} == {0}, "entry r9 not zero")
        rdx_values = [entry["rdx"] for entry in entries]
        _require(rdx_values[0] != rdx_values[1], "two contexts not distinct")
        _require(all(rdx_values[i] == rdx_values[i % 2] for i in range(len(entries))),
                 "rdx contexts not alternating")
        _require(all(entry["selector"] == entries[i % 2]["selector"] for i, entry in enumerate(entries)),
                 "selector does not track rdx context")
        _require(len({entry["selector"] for entry in entries}) == 2, "selector count changed")
        contexts: list[dict[str, Any]] = []
        for parity in (0, 1):
            selected = [returns[i] for i in range(parity, len(returns), 2)]
            values = {row["bits"] for row in selected if row["bits"]}
            contexts.append({
                "entry_ordinal_parity": "even" if parity == 0 else "odd",
                "calls": len(selected),
                "nonzero_calls": sum(bool(row["bits"]) for row in selected),
                "unique_nonzero_bits": len(values),
                "rdx_equals_previous_even_entry": parity == 0,
                "_bits": values,
            })
        _require([(c["calls"], c["nonzero_calls"], c["unique_nonzero_bits"]) for c in contexts]
                 == [(509, 494, 471), (509, 494, 380)], "context cluster counts changed")
        result["contexts"] = contexts
    return result


DIRECT_IDS = (191, 192, 193, 194)
GROUP_ID = 10009
EXPECTED_POLLS = {"run_a": 6157, "run_b": 6159}
EXPECTED_RAW_COUNTS = {
    "run_a": {191: 230, 192: 229, 193: 230, 194: 229},
    "run_b": {191: 230, 192: 229, 193: 230, 194: 229},
}


def _parse_values(path: Path, run_name: str) -> dict[str, Any]:
    with path.open("r", encoding="ascii", newline="") as stream:
        reader = csv.DictReader(stream, delimiter="\t")
        header = ["poll", "ms", "id", "sub_id", "bits", "f32", "time", "progress", "nframe", "ready"]
        _require(reader.fieldnames == header, f"values header mismatch: {run_name}")
        rows = list(reader)
    polls = EXPECTED_POLLS[run_name]
    _require(len(rows) == polls * 8, f"values row count changed: {run_name}")
    expected_targets = {(ident, 0) for ident in DIRECT_IDS} | {(GROUP_ID, ident) for ident in DIRECT_IDS}
    direct: dict[int, list[tuple[int, int, int]]] = {ident: [] for ident in DIRECT_IDS}
    last_ms = -1
    grouped_matches: dict[str, int] = {}
    for poll in range(polls):
        chunk = rows[poll * 8:(poll + 1) * 8]
        _require({(int(raw["id"]), int(raw["sub_id"])) for raw in chunk} == expected_targets,
                 f"poll target set changed at {poll}")
        by_target = {(int(raw["id"]), int(raw["sub_id"])): raw for raw in chunk}
        first = chunk[0]
        # The probe reads its clock for each getter, so a poll straddling a
        # clock tick can have two milliseconds inside one eight-row block.
        # Require nondecreasing row time, not equality across the whole poll.
        for raw in chunk:
            ms = int(raw["ms"])
            _require(ms >= last_ms, f"poll millisecond order changed at {poll}")
            last_ms = ms
        fields = {}
        for key in ("time", "progress"):
            val = float(first[key])
            _require(math.isfinite(val) and all(float(raw[key]) == val for raw in chunk),
                     f"poll {key} changed at {poll}")
            fields[key] = val
        nframe, ready = int(first["nframe"]), int(first["ready"])
        _require(ready in (0, 1) and all(int(raw["nframe"]) == nframe and int(raw["ready"]) == ready for raw in chunk),
                 f"poll frame/ready changed at {poll}")
        for (ident, sub), raw in by_target.items():
            bits = int(raw["bits"])
            _require(int(raw["poll"]) == poll and 0 <= bits <= 0xFFFFFFFF, f"bad target row at {poll}")
            printed = float(raw["f32"])
            _require(math.isfinite(printed) and _bits(printed) == bits, f"target decimal/bits mismatch at poll {poll}")
            if sub == 0:
                direct[ident].append((poll, int(raw["ms"]), bits))
        for ident in DIRECT_IDS:
            raw = by_target[(GROUP_ID, ident)]
            bits = int(raw["bits"])
            grouped_matches[str(ident)] = grouped_matches.get(str(ident), 0) + int(bits == int(by_target[(ident, 0)]["bits"]))
    changes: dict[int, list[dict[str, int]]] = {}
    for ident, samples in direct.items():
        _require(samples[0][2] == 0, f"target {ident} does not start at zero")
        prev = 0
        seen: list[dict[str, int]] = []
        for poll, ms, bits in samples:
            if bits != prev:
                _require(bits != 0, f"target {ident} returns to zero")
                seen.append({"poll": poll, "ms": ms, "bits": bits})
            prev = bits
        observed = [entry["bits"] for entry in seen]
        _require(all(value > 0 and math.isfinite(_f32(value)) for value in observed), f"nonpositive raw target {ident}")
        _require(len(observed) == EXPECTED_RAW_COUNTS[run_name][ident], f"direct change count changed for {ident}")
        changes[ident] = seen
    return {
        "polls": polls,
        "rows": len(rows),
        "targets_per_poll": 8,
        "last_ms": last_ms,
        "grouped_vs_direct_poll_equal_counts": grouped_matches,
        "_changes": changes,
    }


def _greedy_embedding(raw_bits: list[int], return_rows: list[dict[str, Any]]) -> list[int]:
    matched: list[int] = []
    target = 0
    for index, row in enumerate(return_rows):
        if target < len(raw_bits) and row["bits"] == raw_bits[target]:
            matched.append(index)
            target += 1
    return matched


EXPECTED_NATIVE_BITS = {
    "M": {"F6": (0x3d91f595, 0x39ef455d, 0x3bd1d48d), "F9": (0x3b958b5a, 0x3908d9d9, 0x3cea4548)},
    "M1": {"F6": (0x3d92016e, 0x39f11e88, 0x3bd36257), "F9": (0x3b96b315, 0x3916bd07, 0x3d000873)},
    "M2": {"F6": (0x3d91e038, 0x39ecfb96, 0x3bcff149), "F9": (0x3b941d3e, 0x38ef1f7a, 0x3ccea649)},
}


def _parse_native(path: Path) -> dict[str, Any]:
    root = ET.parse(path).getroot()
    _require(root.tag == "stat", "native XML root is not stat")
    groups: dict[str, Any] = {}
    for group in ("M", "M1", "M2"):
        nodes = root.findall(group)
        _require(len(nodes) == 1 and len(list(nodes[0])) == 50, f"native group shape changed: {group}")
        items = [{child.tag: (child.text or "").strip() for child in node} for node in list(nodes[0])]
        _require(all({"M", "S", "Vi", "id"} <= set(item) for item in items), f"native item tags missing: {group}")
        groups[group] = {}
        for factor in ("F6", "F9"):
            occurrences = [item for item in items if item["id"] == "VI_VAR_STAT_RES_" + factor]
            _require(len(occurrences) == 2, f"{group}/{factor}: expected two occurrences")
            percent, normalized = occurrences
            fields = {}
            for name in ("M", "S", "Vi"):
                pval, nval = float(percent[name]), float(normalized[name])
                _require(math.isfinite(pval) and math.isfinite(nval), "nonfinite native value")
                pbits, nbits = _bits(pval), _bits(nval)
                _require(pbits == _bits(_narrow(_narrow(nval) * 100.0)), f"percentage relation failed: {group}/{factor}/{name}")
                fields[name] = nbits
            triple = (fields["M"], fields["S"], fields["Vi"])
            _require(triple == EXPECTED_NATIVE_BITS[group][factor], f"normalized bits changed: {group}/{factor}")
            groups[group][factor] = fields
        for factor in ("F6", "F9"):
            triple = groups[group][factor]
            _require(triple["Vi"] == _bits(_narrow(_f32(triple["S"]) / _f32(triple["M"]))),
                     f"normalized Vi != S/M: {group}/{factor}")
        _require(groups[group]["F9"]["M"] == _bits(_narrow(10.0 * _f32(groups[group]["F6"]["S"]))),
                 f"normalized F9.M != 10*F6.S: {group}")
    return {"groups": groups}


def _audit_run(root: Path, archive: Path, run_name: str) -> dict[str, Any]:
    with_context = run_name == "run_b"
    trace = _parse_trace(archive / run_name / "avx_return_trace.tsv", with_context)
    values = _parse_values(archive / run_name / "native_values.tsv", run_name)
    native = _parse_native(archive / run_name / "native_M.xml")
    _require(len((archive / run_name / "native_hist_h_callback_stream.txt").read_bytes()) == (101180 if run_name == "run_a" else 100883),
             "histogram callback stream size changed")
    log = (archive / run_name / "probe.log").read_text(encoding="utf-8", errors="strict")
    _require("entry_trace records=2036" in log, f"trace count missing from {run_name} log")
    returns = trace["_returns"]
    nonzero_returns = trace["_nonzero_return_set"]
    raw_report: dict[str, Any] = {}
    matched_f6: list[int] = []
    for ident in DIRECT_IDS:
        raw_values = [entry["bits"] for entry in values["_changes"][ident]]
        common = set(raw_values) & nonzero_returns
        embedded = _greedy_embedding(raw_values, returns)
        if ident == 191:
            _require(len(embedded) == len(raw_values), f"F6 raw is not an ordered return subsequence in {run_name}")
            matched_f6 = embedded
        else:
            _require(len(embedded) < len(raw_values),
                     f"unexpected complete ordered membership for direct {ident} in {run_name}")
        if ident in (192, 194):
            _require(not common and not embedded, f"unexpected nonzero membership for direct {ident} in {run_name}")
        raw_report[str(ident)] = {
            "nonzero_changes": len(raw_values),
            "unique_nonzero_bits": len(set(raw_values)),
            "unique_bits_found_in_nonzero_returns": len(common),
            "greedy_ordered_matches": len(embedded),
            "all_changes_in_order": len(embedded) == len(raw_values),
            "sequence_sha256_u32le": _sha(struct.pack("<" + "I" * len(raw_values), *raw_values)),
        }
    _require(len(matched_f6) == 230, f"F6 ordered match count changed in {run_name}")
    gaps: dict[str, int] = {}
    parities = {"even": 0, "odd": 0}
    for left, right in zip(matched_f6, matched_f6[1:]):
        gaps[str(right - left)] = gaps.get(str(right - left), 0) + 1
    for ordinal in matched_f6:
        parities["even" if ordinal % 2 == 0 else "odd"] += 1
    _require(gaps == {"4": 197, "6": 31, "10": 1} and parities == {"even": 230, "odd": 0},
             f"F6 return spacing/parity changed in {run_name}")
    report: dict[str, Any] = {
        "trace": {key: val for key, val in trace.items() if not key.startswith("_") and key != "contexts"},
        "values": {key: val for key, val in values.items() if not key.startswith("_")},
        "raw_targets": raw_report,
        "f6_embedding": {
            "all_230_changes_observed_in_order": True,
            "first_return_ordinal": matched_f6[0],
            "last_return_ordinal": matched_f6[-1],
            "gaps_between_matched_call_ordinals": {key: gaps[key] for key in sorted(gaps, key=int)},
            "matched_return_ordinal_parities": parities,
            "unique_normalized_bits_found_in_any_nonzero_return": 0,
        },
        "native_normalized": native["groups"],
    }
    normalized_bits = {value for group in native["groups"].values() for factor in group.values() for value in factor.values()}
    _require(len(normalized_bits) == 18 and not (normalized_bits & nonzero_returns),
             "normalized bit unexpectedly equals a return value")
    _require(len(nonzero_returns) == 613, f"unique nonzero return count changed in {run_name}")
    if with_context:
        first_bits = trace["contexts"][0]["_bits"]
        second_bits = trace["contexts"][1]["_bits"]
        _require(all(returns[ordinal]["bits"] in first_bits and ordinal % 2 == 0 for ordinal in matched_f6),
                 "F6 matched outside first alternating context")
        # Each raw value is checked against both clusters separately. Only the
        # first cluster supplies the complete ordered raw-191 subsequence.
        second_rows = [returns[i] for i in range(1, len(returns), 2)]
        raw_191 = [x["bits"] for x in values["_changes"][191]]
        second_ordered = len(_greedy_embedding(raw_191, second_rows))
        _require(second_ordered < 230, "second context unexpectedly supplies full F6 sequence")
        report["trace"]["contexts"] = [{key: val for key, val in c.items() if not key.startswith("_")} for c in trace["contexts"]]
        report["f6_embedding"].update({
            "all_matches_in_first_alternating_context": True,
            "matches_in_second_alternating_context": 0,
            "second_context_ordered_subsequence_matches": second_ordered,
        })
    return report


def audit_archive(root: Path = ROOT, archive: Path | None = None, verify_pins: bool = True,
                  verify_vendor: bool = True) -> dict[str, Any]:
    root, archive = Path(root), Path(archive) if archive is not None else Path(root) / "analysis" / "native_avx_return_trace_r66"
    verification: dict[str, Any] = {}
    if verify_pins:
        for rel, pin in FILE_PINS.items():
            verification.setdefault("archive", {})[rel] = _check_pin(archive, rel, pin)
    if verify_vendor:
        for rel, pin in VENDOR_PINS.items():
            verification.setdefault("vendor_and_stimulus", {})[rel] = _check_pin(root, rel, pin)
    runs = {run: _audit_run(root, archive, run) for run in ("run_a", "run_b")}
    _require(runs["run_a"]["native_normalized"] == runs["run_b"]["native_normalized"],
             "normalized native bits differ across captures")
    for ident in DIRECT_IDS:
        a, b = runs["run_a"]["raw_targets"][str(ident)], runs["run_b"]["raw_targets"][str(ident)]
        _require(a["sequence_sha256_u32le"] == b["sequence_sha256_u32le"], f"raw sequence differs across runs for {ident}")
    return {
        "schema": SCHEMA,
        "status": "diagnostic-native-return-observation-only",
        "verification": verification,
        "runs": runs,
        "conclusions": {
            "direct_f6_191_nonzero_changes_are_ordered_returns": {"run_a": "230/230", "run_b": "230/230"},
            "direct_f9_194_nonzero_changes_in_nonzero_returns": {"run_a": 0, "run_b": 0},
            "same_raw_191_sequence_across_runs": True,
            "same_raw_194_sequence_across_runs": True,
            "same_18_normalized_native_bits_across_runs": True,
            "return_values_are_not_normalized_outputs": True,
        },
        "production_integrated": False,
        "limitations": [
            "Diagnostic in-process return observations on this Windows run and configuration only; not a formal guarantee of internal scheduling.",
            "The nonzero F6 raw changes are embedded in the first alternating return context; F9 raw 194 was not identified among nonzero returns.",
            "Return values are upstream intermediate scalars, not native M/S/Vi. Window length, fill/release decisions, input image provenance, other factors and histogram bins remain unknown.",
            "Polled GetVarF1 snapshots are not a per-frame event bus. No report XML is produced by this audit.",
        ],
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, help="write deterministic UTF-8 JSON to this path")
    args = parser.parse_args(argv)
    try:
        result = audit_archive()
        encoded = (json.dumps(result, ensure_ascii=False, indent=2, sort_keys=True) + "\n").encode("utf-8")
        digest = _sha(encoded)
        if args.output:
            args.output.parent.mkdir(parents=True, exist_ok=True)
            args.output.write_bytes(encoded)
        print(f"OK {SCHEMA}: runs=2 raw191=230/230_each unique_returns={result['runs']['run_a']['trace']['nonzero_return_unique_bits']} ordered_matches=460 native_comparisons=0 json_sha256={digest}")
        return 0
    except (AuditError, OSError, ET.ParseError) as exc:
        print(f"AUDIT ERROR: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
