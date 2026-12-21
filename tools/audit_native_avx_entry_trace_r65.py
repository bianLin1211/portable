#!/usr/bin/env python3
"""Read-only audit of R65: entries into one method of the loaded AVX engine.

This checks saved evidence only.  It never loads or instruments a vendor DLL.
The trace is of entry-time arguments; it is not a result-value trace.
"""
from __future__ import annotations

import hashlib
import json
import math
import re
import struct
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ARCHIVE = "analysis/native_avx_entry_trace_r65"
SCHEMA = "vibra.native-avx-entry-trace-audit-r65/v1"
FILE_PINS = {
    "native_avx_entry_probe.cpp": (20705, "8cf902bf84e1568e330f175fb42dd8e13d26de87cbc49efb426eede1e0821358"),
    "native_M.xml": (714826, "8f5e5f19969e2f05449e6fe95e324a74bd321c625deac410d0e477d000c72375"),
    "native_values.tsv": (3004675, "0f45c0d481178185406c49654773e0d6e227a64bb14813df2fa54bbfb5352e1e"),
    "native_hist_h_callback_stream.txt": (100883, "2684857b7a322c8ae9eefaabb1ea403123cde47a2c3afb40246d3c989e1c56de"),
    "native_var_events.csv": (65995, "a212a846901aa328795f6670bad99a35b5dbad7700b9e57322c7db49be528eb3"),
    "probe.log": (38364, "8d2f13691fe8b1552b8c85b395f930cc7c8477a9d4ca2aa02deb78e0c7fd13b9"),
    "procdt_entry_trace.tsv": (81550, "6d1fe6e4213871f0cb92e0e9d5bd78522f0077932332ccd1815178b5dfc55c4c"),
}
CAPTURE_PIN = (2806, "36c38dd6187bdaaa935c7c1787b2cfda5540256555d73c22eabfcbd6b4b36411")
VENDOR_PINS = {
    "Vibraimage_SDK/run/ViEngine.dll": (5109760, "5b58bde149b27d0d48acae17304d8cd98d67d09cbea929e8b81b6635c3de977f"),
    "Vibraimage_SDK/run/ViEngineAVX.dll": (5110784, "29bbebf414c56d54c11b834ad9cee6aef227614476c13feb9fb6cfa060887d5f"),
    "Vibraimage_SDK/run/ViEngineSSE.dll": (5099008, "595a2c9ae8ea0981a47dd97e49a109cb63f54a1ec69ddb8f300010aca7aa6ff9"),
    "Vibraimage_SDK/run/ViEngineEx.dll": (1686016, "5ed4aec728c0c660eaedd674c235ff34ec1e81192bcb916c752098944deca8ba"),
    "Vibraimage_SDK/run/ViEngineExAPI.dll": (192512, "c9610dfc99ae6aea15724f54cbf19d82be9ad4c364b449f4ea5dbc23d2f1bba4"),
    "Vibraimage_SDK/run/ViEngineEx_dbg.dll": (3106304, "9ab75190dc78884b971d61058440580014e41c4edba454f65012a57618d754c4"),
    "analysis/native_f6f9_time_windows_r58/stimulus.avi": (9364974, "88d46c015d0049d4b221940ca59a439faeafbed1e72d81b53bfe216d4b2d905f"),
}
EXPECTED_NORMALIZED = {
    "M": {
        "F6": ("3d91f595", "39ef455d", "3bd1d48d"),
        "F9": ("3b958b5a", "3908d9d9", "3cea4548"),
    },
    "M1": {
        "F6": ("3d92016e", "39f11e88", "3bd36257"),
        "F9": ("3b96b315", "3916bd07", "3d000873"),
    },
    "M2": {
        "F6": ("3d91e038", "39ecfb96", "3bcff149"),
        "F9": ("3b941d3e", "38ef1f7a", "3ccea649"),
    },
}
SENTINEL = 0x7F7FFFFF


def _digest(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _check_pin(path: Path, pin: tuple[int, str]) -> dict:
    data = path.read_bytes()
    actual = (len(data), _digest(data))
    if actual != pin:
        raise ValueError(f"pin mismatch: {path}")
    return {"bytes": actual[0], "sha256": actual[1], "match": True}


def _must_false(condition: bool, detail: str) -> None:
    if condition:
        raise ValueError(detail)


def _float32_from_bits(bits: int) -> float:
    return struct.unpack("<f", struct.pack("<I", bits))[0]


def _bits_from_float32(value: float) -> int:
    return struct.unpack("<I", struct.pack("<f", value))[0]


def _parse_trace(raw: bytes) -> dict:
    header = b"sequence\tqpc\trdx\trcx\tr9\tparam3_bits\tparam3_f32\ttid\r\n"
    _must_false(not raw.startswith(header), "unexpected trace header")
    lines = raw[len(header):].decode("utf-8").splitlines()
    _must_false(len(lines) != 1020, "trace record count")
    records = []
    for number, line in enumerate(lines):
        fields = line.split("\t")
        _must_false(len(fields) != 8, f"trace field count at record {number}")
        seq, qpc, rdx, rcx, r9, bits, tid = [int(x) for x in fields[:6] + fields[7:]]
        _must_false(any(x < 0 for x in (seq, qpc, rdx, rcx, r9, tid)), f"negative trace field at {number}")
        _must_false(seq != number, f"nonconsecutive trace sequence at {number}")
        _must_false(not 0 <= bits <= 0xffffffff, f"invalid trace bits at {number}")
        value = float(fields[6])
        _must_false(_bits_from_float32(value) != bits or not math.isfinite(value), f"trace float bits mismatch at {number}")
        _must_false(value < 0, f"trace value is negative at {number}")
        if records:
            _must_false(qpc <= records[-1]["qpc"], f"QPC is not strictly increasing at {number}")
        records.append({"seq": seq, "qpc": qpc, "rdx": rdx, "rcx": rcx, "r9": r9, "bits": bits, "tid": tid})
    _must_false(len({r["tid"] for r in records}) != 1, "trace thread changed")
    _must_false(len({r["rcx"] for r in records}) != 1, "trace receiver address changed")
    _must_false(any(r["r9"] != 0 for r in records), "trace index was not zero")
    pointers = []
    for r in records:
        if r["rdx"] not in pointers:
            pointers.append(r["rdx"])
    _must_false(len(pointers) != 2, "expected two alternating destination pointers")
    pairs = [records[i:i + 2] for i in range(0, len(records), 2)]
    _must_false(any(a["rdx"] != pointers[0] or b["rdx"] != pointers[1] for a, b in pairs), "destination pointers do not alternate")
    _must_false(any((a["bits"] == SENTINEL) != (b["bits"] == SENTINEL) for a, b in pairs), "sentinel is unpaired")
    finite_pairs = [(a, b) for a, b in pairs if a["bits"] != SENTINEL]
    _must_false(len(finite_pairs) != 230, "finite-pair count")
    _must_false(any(a["bits"] <= 0 or a["bits"] & 0x80000000 for a, _ in finite_pairs), "nonpositive first argument")
    _must_false(any(b["bits"] <= 0 or b["bits"] & 0x80000000 for _, b in finite_pairs), "nonpositive second argument")
    same = sum(a["bits"] == b["bits"] for a, b in finite_pairs)
    _must_false(same != 1, "finite-pair equality count")
    return {
        "records": len(records), "pairs": len(pairs), "sentinel_pairs": len(pairs) - len(finite_pairs),
        "finite_pairs": len(finite_pairs), "finite_pairs_with_equal_arguments": same,
        "qpc_first": records[0]["qpc"], "qpc_last": records[-1]["qpc"],
        "receiver": records[0]["rcx"], "destinations": pointers, "tid": records[0]["tid"],
        "index_values": sorted({r["r9"] for r in records}),
        "first_stream": [a["bits"] for a, _ in finite_pairs],
        "second_stream": [b["bits"] for _, b in finite_pairs],
    }


def _parse_values(raw: bytes) -> dict:
    lines = raw.decode("utf-8").splitlines()
    header = "poll\tms\tid\tsub_id\tbits\tf32\ttime\tprogress\tnframe\tready"
    _must_false(not lines or lines[0] != header, "unexpected scalar TSV header")
    expected = {(191, 0), (192, 0), (193, 0), (194, 0),
                (10009, 191), (10009, 192), (10009, 193), (10009, 194)}
    rows_by_poll: dict[int, dict[tuple[int, int], tuple[int, int]]] = {}
    for number, line in enumerate(lines[1:], 2):
        fields = line.split("\t")
        _must_false(len(fields) != 10, f"TSV field count at line {number}")
        poll, ms, ident, sub = map(int, fields[:4])
        _must_false(min(poll, ms, ident, sub) < 0, f"negative integer at line {number}")
        bits = int(fields[4])
        _must_false(not 0 <= bits <= 0xffffffff or str(bits) != fields[4], f"noncanonical bits at line {number}")
        value = float(fields[5])
        packed = _bits_from_float32(value)
        _must_false(packed != bits or not math.isfinite(value) or math.copysign(1.0, value) < 0,
                    f"non-roundtripping or negative finite scalar at line {number}")
        for token in fields[6:]:
            _must_false(not math.isfinite(float(token)), f"nonfinite status at line {number}")
        key = (ident, sub)
        _must_false(key not in expected or key in rows_by_poll.setdefault(poll, {}),
                    f"unexpected or duplicate target at line {number}")
        rows_by_poll[poll][key] = (ms, bits)
    polls = sorted(rows_by_poll)
    _must_false(polls != list(range(len(polls))) or any(set(rows_by_poll[p]) != expected for p in polls),
                "polls are not complete and contiguous")
    series = {}
    for ident in (191, 192, 193, 194):
        collapsed = []
        for poll in polls:
            bits = rows_by_poll[poll][(ident, 0)][1]
            if not collapsed or collapsed[-1] != bits:
                collapsed.append(bits)
        _must_false(not collapsed or collapsed[0] != 0, f"direct {ident} does not start with a zero run")
        nonzero = collapsed[1:]
        _must_false(any(b == 0 or b & 0x80000000 for b in nonzero), f"direct {ident} has nonpositive value after leading zero")
        _must_false(any(not math.isfinite(_float32_from_bits(b)) for b in nonzero), f"direct {ident} has nonfinite value")
        series[ident] = nonzero
    return {"polls": len(polls), "rows": len(lines) - 1, "targets_per_poll": len(expected),
            "first_poll_ms": rows_by_poll[polls[0]][(191, 0)][0],
            "last_poll_ms": rows_by_poll[polls[-1]][(191, 0)][0], "direct_streams": series}


def _parse_native(raw: bytes) -> dict:
    root = ET.fromstring(raw)
    _must_false(root.tag != "stat" or [node.tag for node in root][:3] != ["M", "M1", "M2"], "unexpected native M outline")
    result = {}
    for group in ("M", "M1", "M2"):
        items = root.find(group).findall("item")
        _must_false(len(items) != 50, f"native item count in {group}")
        found = {"F6": [], "F9": []}
        for item in items:
            ident = item.findtext("id")
            if ident in ("VI_VAR_STAT_RES_F6", "VI_VAR_STAT_RES_F9"):
                factor = "F6" if ident.endswith("F6") else "F9"
                found[factor].append([_bits_from_float32(float(item.findtext(key))) for key in ("M", "S", "Vi")])
        _must_false(any(len(found[f]) != 2 for f in found), f"factor occurrence count in {group}")
        selected = {}
        for factor, rows in found.items():
            scaled, normalized = rows
            _must_false(tuple(f"{x:08x}" for x in normalized) != EXPECTED_NORMALIZED[group][factor],
                        f"native normalized F6/F9 bits changed at {group}/{factor}")
            for p, n in zip(scaled, normalized):
                scaled_value = _float32_from_bits(p)
                norm_value = _float32_from_bits(n)
                _must_false(_bits_from_float32(100.0 * norm_value) != p,
                            f"percentage companion mismatch at {group}/{factor}")
                _must_false(not math.isfinite(scaled_value) or scaled_value <= 0.0, f"percentage out of range at {group}/{factor}")
            selected[factor] = [f"0x{x:08x}" for x in normalized]
        f6m, f6s, f6vi = selected["F6"]
        f9m, f9s, f9vi = selected["F9"]
        m6, s6, v6 = [int(x, 16) for x in selected["F6"]]
        m9, s9, v9 = [int(x, 16) for x in selected["F9"]]
        _must_false(_bits_from_float32(_float32_from_bits(s6) / _float32_from_bits(m6)) != v6, "F6 Vi relation")
        _must_false(_bits_from_float32(10.0 * _float32_from_bits(s6)) != m9, "F9.M relation")
        _must_false(_bits_from_float32(_float32_from_bits(s9) / _float32_from_bits(m9)) != v9, "F9 Vi relation")
        result[group] = selected
    return result


def audit(root: Path = ROOT, verify_pins: bool = True) -> dict:
    root = Path(root)
    archive = root / ARCHIVE
    verification = {}
    if verify_pins:
        verification["files"] = {name: _check_pin(archive / name, pin) for name, pin in FILE_PINS.items()}
        verification["capture"] = _check_pin(archive / "capture.json", CAPTURE_PIN)
        verification["vendor_and_stimulus"] = {name: _check_pin(root / name, pin) for name, pin in VENDOR_PINS.items()}
    capture = json.loads((archive / "capture.json").read_bytes())
    _must_false(capture["schema"] != "vibra.native-avx-entry-capture-r65/v1", "unexpected capture schema")
    process = capture["process"]
    _must_false((process["exit_code"], process["wall_ms"], process["dialogs_clicked"]) != (0, 33547, 6),
                "capture process metadata mismatch")
    log = (archive / "probe.log").read_bytes().decode("utf-8")
    entry = re.findall(r"\[(\d+) ms\] entry_trace=base=(\d+) address=(\d+) original_first_byte=(\d+) selftest_result=(-?\d+) selftest_records=(\d+)", log)
    _must_false(len(entry) != 1 or entry[0][3:] != ("72", "42", "1"), "entry trace setup or self-test log mismatch")
    start = re.findall(r"\[(\d+) ms\] base Start returned 1", log)
    stop = re.findall(r"\[(\d+) ms\] base Stop returned", log)
    final = re.findall(r"\[(\d+) ms\] entry_trace records=(\d+)", log)
    _must_false(len(start) != 1 or len(stop) != 1 or len(final) != 1 or final[0][1] != "1020", "trace lifecycle log mismatch")
    ms, base, address, first = map(int, entry[0][:4])
    rva = 0x383970
    _must_false(base != 140733098426368 or address != base + rva or first != 0x48, "traced module address mismatch")
    _must_false(int(start[0]) != 14828 or int(stop[0]) != 33359 or ms != 14828, "trace lifecycle timing mismatch")
    modules = {}
    for stage, name, module_base, size in re.findall(r"module (\w+) (\S+) base=(\d+) bytes=(\d+)", log):
        modules.setdefault(name, {})[stage] = (int(module_base), int(size))
    avx_name = "ViEngineAVX.dll"
    _must_false(set(modules.get(avx_name, {})) != {"after_start", "after_configure"}, "AVX loaded stages mismatch")
    _must_false(modules[avx_name]["after_start"] != (base, 5144576), "AVX base or mapped size mismatch")
    _must_false("before_load" in modules[avx_name] or "after_explicit_load" in modules[avx_name], "AVX unexpectedly loaded before Start")
    _must_false("before_load" not in modules.get("ViEngine.dll", {}) or "after_start" not in modules.get("ViEngine.dll", {}),
                "generic ViEngine not observed throughout capture")
    finished = re.search(r"\[33375 ms\] finished polls=(\d+) start=(\d+) pulsed=(\d+) session_started=(\d+) M=(\d+) HIST_H_calls=(\d+) HIST_H_bytes=(\d+) elapsed_ms=(\d+)", log)
    _must_false(finished is None, "finished summary is missing")
    _must_false(tuple(map(int, finished.groups())) != (6159, 1, 1, 1, 714826, 1629, 100883, 32875), "finished summary mismatch")
    trace = _parse_trace((archive / "procdt_entry_trace.tsv").read_bytes())
    values = _parse_values((archive / "native_values.tsv").read_bytes())
    _must_false(values["polls"] != 6159 or values["rows"] != 49272 or values["targets_per_poll"] != 8, "scalar TSV outline mismatch")
    direct = values["direct_streams"]
    _must_false({k: len(v) for k, v in direct.items()} != {191: 230, 192: 229, 193: 230, 194: 229}, "direct stream change counts mismatch")
    matches = {
        "first_stream_vs_direct_193": sum(a == b for a, b in zip(trace["first_stream"], direct[193])),
        "second_stream_vs_direct_191": sum(a == b for a, b in zip(trace["second_stream"], direct[191])),
        "first_stream_vs_direct_191": sum(a == b for a, b in zip(trace["first_stream"], direct[191])),
        "second_stream_vs_direct_193": sum(a == b for a, b in zip(trace["second_stream"], direct[193])),
        "first_stream_vs_direct_194": sum(a == b for a, b in zip(trace["first_stream"], direct[194])),
        "second_stream_vs_direct_194": sum(a == b for a, b in zip(trace["second_stream"], direct[194])),
    }
    _must_false(matches["first_stream_vs_direct_193"] != 230 or matches["second_stream_vs_direct_191"] != 230,
                "traced arguments do not reproduce the expected direct streams")
    _must_false(matches["first_stream_vs_direct_191"] != 1 or matches["second_stream_vs_direct_193"] != 1,
                "cross-stream equality count unexpected")
    native = _parse_native((archive / "native_M.xml").read_bytes())
    def stream_summary(stream: list[int]) -> dict:
        return {"nonzero_changes": len(stream), "first_bits": f"0x{stream[0]:08x}", "last_bits": f"0x{stream[-1]:08x}",
                "first_value": _float32_from_bits(stream[0]), "last_value": _float32_from_bits(stream[-1])}
    return {
        "schema": SCHEMA,
        "status": "actual-avx-entry-trace-with-input-attribution",
        "scope": "One Windows diagnostic capture of the actually loaded AVX variant; entry arguments only, not a raw input producer or native XML implementation.",
        "verification": verification,
        "observed_target": {"module": avx_name, "rva": f"0x{rva:x}", "runtime_base": base, "runtime_address": address,
                            "original_first_byte": first, "selftest_result": 42, "selftest_records": 1,
                            "installed_after_start_before_configure": True},
        "lifecycle": {"start_returned_ms": int(start[0]), "stop_returned_ms": int(stop[0]),
                      "vendor_entry_records_written": int(final[0][1]), "trace_data_rows": trace["records"]},
        "trace": {k: trace[k] for k in ("records", "pairs", "sentinel_pairs", "finite_pairs", "finite_pairs_with_equal_arguments",
                                         "qpc_first", "qpc_last", "receiver", "destinations", "tid", "index_values")},
        "direct_values": {"polls": values["polls"], "rows": values["rows"], "targets_per_poll": values["targets_per_poll"],
                          "first_poll_ms": values["first_poll_ms"], "last_poll_ms": values["last_poll_ms"],
                          "nonzero_change_counts": {str(k): len(direct[k]) for k in (191, 192, 193, 194)},
                          "F6_like_191": stream_summary(direct[191]), "F6_like_193": stream_summary(direct[193]),
                          "F9_like_194": stream_summary(direct[194])},
        "comparisons": {"first_trace_stream": stream_summary(trace["first_stream"]),
                        "second_trace_stream": stream_summary(trace["second_stream"]),
                        "exact_position_and_bit_matches": matches},
        "native_normalized_bits": native,
        "outputs": {"native_xml_bytes": len((archive / "native_M.xml").read_bytes()),
                    "hist_h_vendor_callback_bytes": len((archive / "native_hist_h_callback_stream.txt").read_bytes()),
                    "finished_summary": {"polls": 6159, "M_XML_bytes": 714826, "HIST_H_calls": 1629, "HIST_H_bytes": 100883}},
        "limitations": [
            "The dynamic trace establishes entry hits and exact argument sequences for this one Windows capture only.",
            "XMM2 is already equal to native direct variables at function entry; this does not identify their image-processing producer or the native histH builder.",
            "Static disassembly was inspected separately with capstone/pefile; this stdlib auditor proves the saved dynamic facts and native normalized output bits, not the implementation of the routine.",
            "Entry-only logging does not capture return values, object memory changes, all six static call sites, or other engine modes/variants.",
            "The vendor callback stream is retained as observed bytes, not presented as a reconstructed native histH XML.",
        ],
        "production_integrated": False,
        "native_xml_acceptance": {"measurement_factors": False, "hist_h": False},
    }


def main(argv: list[str] | None = None) -> int:
    args = list(sys.argv[1:] if argv is None else argv)
    if len(args) not in (0, 2) or (args and args[0] != "--output"):
        print(f"usage: {Path(__file__).name} [--output PATH]", file=sys.stderr)
        return 2
    try:
        result = audit()
        text = json.dumps(result, ensure_ascii=False, indent=2) + "\n"
        if args:
            Path(args[1]).write_bytes(text.encode("utf-8"))
        print(f"OK {SCHEMA}: records={result['trace']['records']} finite_pairs={result['trace']['finite_pairs']} "
              f"first_stream_193={result['comparisons']['exact_position_and_bit_matches']['first_stream_vs_direct_193']}/230 "
              f"second_stream_191={result['comparisons']['exact_position_and_bit_matches']['second_stream_vs_direct_191']}/230 "
              f"json_sha256={_digest(text.encode('utf-8'))}")
        return 0
    except (OSError, ValueError, KeyError, TypeError, ET.ParseError) as error:
        print(f"ERROR {SCHEMA}: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
