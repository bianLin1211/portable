#!/usr/bin/env python3
"""Read-only audit of the R64 native entry-trace diagnostic.

This checks a captured, Windows-only probe run.  It is not a detector or a
portable measurement implementation and never loads the vendor binaries.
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
ARCHIVE = Path("analysis/native_procdt_entry_trace_r64")
FILE_PINS = {
    "native_M.xml": (713465, "2649b9c0279d4d12a1a91dddfa1cd43f3a8c320f408b6948a8fd421826e90d3f"),
    "native_hist_h_callback_stream.txt": (100883, "e299cf6c6c46a853b78271207e097f26ffdef2af875f3e1d86c860a0a913e284"),
    "native_values.tsv": (2969739, "86b166849ef05a8f9c5de80a7bd8569e4ae385e27a18744498583ea3e3a0058b"),
    "native_var_events.csv": (65995, "46fa20061768693d13e9313fc6433faef571bb6a07ce27b442406cc738eb05ef"),
    "probe.log": (15568, "eafcc604836ca53338b27c60e771979c3f85be9c39b5340266e8fb9e6bad5f39"),
    "procdt_entry_trace.tsv": (52, "7d67a0002c5c673698d79f8ffade40760c07ab72d3a5a88ae38ee9c4fcd342b7"),
    "native_procdt_probe.cpp": (19729, "4eccd34942c84063bae94f96bfdf21ef584cb0d949ccda8569a2f7325929b12e"),
}
CAPTURE_PIN = (2888, "05b345972e1ad84c90a80498b8ad4bb1249335f4044cc50267b27f7391dc9b62")
VENDOR_PINS = {
    "Vibraimage_SDK/run/ViEngine.dll": (5109760, "5b58bde149b27d0d48acae17304d8cd98d67d09cbea929e8b81b6635c3de977f"),
    "Vibraimage_SDK/run/ViEngineEx.dll": (1686016, "5ed4aec728c0c660eaedd674c235ff34ec1e81192bcb916c752098944deca8ba"),
    "Vibraimage_SDK/run/ViEngineExAPI.dll": (192512, "c9610dfc99ae6aea15724f54cbf19d82be9ad4c364b449f4ea5dbc23d2f1bba4"),
    "Vibraimage_SDK/lib/ViEngineExAPI.lib": (15382, "f11d7e60c742a074261a3f9007fddc94a4c45af0659a9d5033e1a8e3a0bb9188"),
    "Vibraimage_SDK/run/ffmpeg.exe": (68689920, "d31ebba89cb8769ee3b4de88c17d06fef6a00d818ff464e72740d4e7f0584aa7"),
    "analysis/native_f6f9_time_windows_r58/stimulus.avi": (9364974, "88d46c015d0049d4b221940ca59a439faeafbed1e72d81b53bfe216d4b2d905f"),
}
SCHEMA = "vibra.native-procdt-entry-trace-audit-r64/v1"


def _digest(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _check_pin(path: Path, pin: tuple[int, str]) -> dict:
    data = path.read_bytes()
    actual = (len(data), _digest(data))
    if actual != pin:
        raise ValueError(f"pin mismatch: {path}")
    return {"bytes": actual[0], "sha256": actual[1], "match": True}


def _parse_values(raw: bytes) -> dict:
    lines = raw.decode("utf-8").splitlines()
    header = "poll\tms\tid\tsub_id\tbits\tf32\ttime\tprogress\tnframe\tready"
    if not lines or lines[0] != header:
        raise ValueError("unexpected scalar TSV header")
    expected = {(191, 0), (192, 0), (193, 0), (194, 0),
                (10009, 191), (10009, 192), (10009, 193), (10009, 194)}
    rows_by_poll: dict[int, dict[tuple[int, int], tuple[int, int]]] = {}
    for number, line in enumerate(lines[1:], 2):
        fields = line.split("\t")
        if len(fields) != 10:
            raise ValueError(f"TSV field count at line {number}")
        poll, ms, ident, sub = map(int, fields[:4])
        if poll < 0 or ms < 0 or ident < 0 or sub < 0:
            raise ValueError(f"negative integer at line {number}")
        bits = int(fields[4])
        if not 0 <= bits <= 0xffffffff or str(bits) != fields[4]:
            raise ValueError(f"noncanonical bits at line {number}")
        value = float(fields[5])
        packed = struct.unpack("<I", struct.pack("<f", value))[0]
        if packed != bits or not math.isfinite(value) or math.copysign(1.0, value) < 0:
            raise ValueError(f"non-roundtripping or negative finite scalar at line {number}")
        for token in fields[6:]:
            if not math.isfinite(float(token)):
                raise ValueError(f"nonfinite status at line {number}")
        key = (ident, sub)
        if key not in expected or key in rows_by_poll.setdefault(poll, {}):
            raise ValueError(f"unexpected or duplicate target at line {number}")
        rows_by_poll[poll][key] = (ms, bits)
    polls = sorted(rows_by_poll)
    if polls != list(range(len(polls))) or any(set(rows_by_poll[p]) != expected for p in polls):
        raise ValueError("polls are not complete and contiguous")
    series = {}
    for ident in (191, 192, 193, 194):
        collapsed = []
        for poll in polls:
            bits = rows_by_poll[poll][(ident, 0)][1]
            if not collapsed or collapsed[-1] != bits:
                collapsed.append(bits)
        if not collapsed or collapsed[0] != 0:
            raise ValueError(f"direct {ident} does not start with a zero run")
        nonzero = collapsed[1:]
        if any(b == 0 or b & 0x80000000 for b in nonzero):
            raise ValueError(f"direct {ident} has nonpositive value after leading zero")
        series[str(ident)] = {"collapsed_including_leading_zero": len(collapsed),
                              "nonzero_changes": len(nonzero),
                              "first_nonzero_bits_hex": f"0x{nonzero[0]:08x}",
                              "last_nonzero_bits_hex": f"0x{nonzero[-1]:08x}"}
    return {"polls": len(polls), "rows": len(lines) - 1, "targets_per_poll": len(expected),
            "first_poll_ms": rows_by_poll[polls[0]][(191, 0)][0],
            "last_poll_ms": rows_by_poll[polls[-1]][(191, 0)][0], "direct": series}


def audit(root: Path = ROOT, verify_pins: bool = True) -> dict:
    root = Path(root)
    archive = root / ARCHIVE
    verification = {}
    if verify_pins:
        verification["files"] = {name: _check_pin(archive / name, pin) for name, pin in FILE_PINS.items()}
        verification["capture"] = _check_pin(archive / "capture.json", CAPTURE_PIN)
        verification["vendor_and_stimulus"] = {name: _check_pin(root / name, pin) for name, pin in VENDOR_PINS.items()}
    capture = json.loads((archive / "capture.json").read_bytes())
    if capture["schema"] != "vibra.native-procdt-entry-trace-r64-capture/v1":
        raise ValueError("unexpected capture schema")
    if capture["probe"]["local_self_test"] != {"result": 42, "records": 1}:
        raise ValueError("capture self-test record mismatch")
    log = (archive / "probe.log").read_bytes().decode("utf-8")
    entry = re.findall(r"\[(\d+) ms\] entry_trace=base=(\d+) address=(\d+) original_first_byte=(\d+) selftest_result=(-?\d+) selftest_records=(\d+)", log)
    if len(entry) != 1 or entry[0][3:] != ("72", "42", "1"):
        raise ValueError("entry trace setup or self-test log mismatch")
    start = re.findall(r"\[(\d+) ms\] base Start returned 1", log)
    stop = re.findall(r"\[(\d+) ms\] base Stop returned", log)
    final = re.findall(r"\[(\d+) ms\] entry_trace records=(\d+)", log)
    if len(start) != len(stop) != len(final) or len(start) != 1 or final[0][1] != "0":
        raise ValueError("entry trace lifecycle or zero-count log mismatch")
    expected_first = capture["first_configuration"]
    if (int(start[0]), int(stop[0]), int(final[0][1])) != (expected_first["base_ms"], expected_first["stop_ms"], expected_first["records"]):
        raise ValueError("capture lifecycle differs from probe log")
    trace = (archive / "procdt_entry_trace.tsv").read_bytes()
    trace_header = b"sequence\tqpc\trdx\trcx\tr9\tparam3_bits\tparam3_f32\ttid\r\n"
    if trace != trace_header:
        raise ValueError("entry trace has data records or unexpected header")
    values = _parse_values((archive / "native_values.tsv").read_bytes())
    xml = ET.fromstring((archive / "native_M.xml").read_bytes())
    if xml.tag != "stat" or [node.tag for node in xml][:3] != ["M", "M1", "M2"]:
        raise ValueError("unexpected native M XML outline")
    hist = (archive / "native_hist_h_callback_stream.txt").read_bytes()
    result = {
        "schema": SCHEMA,
        "status": "bounded-negative-entry-trace",
        "scope": "one first-configuration Windows diagnostic run; not an algorithm, portability claim, or proof about other binaries, modes, or call paths",
        "verification": verification,
        "setup": {"base": int(entry[0][1]), "address": int(entry[0][2]),
                  "original_first_byte": int(entry[0][3]),
                  "local_self_test_result": int(entry[0][4]),
                  "local_self_test_records": int(entry[0][5]),
                  "installed_before_engine_construction": True},
        "lifecycle": {"base_start_returned_ms": int(start[0]), "stop_returned_ms": int(stop[0]),
                      "vendor_entry_records_written": int(final[0][1]), "trace_data_rows": 0},
        "observed_outputs": {"native_xml_bytes": len((archive / "native_M.xml").read_bytes()),
                             "native_xml_outline": ["M", "M1", "M2"],
                             "hist_h_stream_bytes": len(hist), "hist_h_calls_logged": 1629,
                             "values": values},
        "limitations": ["One in-process diagnostic on the installed Windows x64 vendor DLLs and first tested configuration.",
                        "The INT3 target was FUN_1803839d0 in the static reference disassembly; vtable or inlining relationships to it were not established dynamically.",
                        "Zero entries refutes using that address as this run's raw F6/F9 producer, not all possible reverse-engineering routes.",
                        "The scratch INT3 instrumentation is not included in production or as a supported application feature."],
        "production_integrated": False,
        "native_xml_acceptance": {"measurement_factors": False, "hist_h": False},
    }
    return result


def main(argv: list[str] | None = None) -> int:
    args = list(sys.argv[1:] if argv is None else argv)
    if len(args) not in (0, 2) or (args and args[0] != "--output"):
        print(f"usage: {Path(__file__).name} [--output PATH]", file=sys.stderr)
        return 2
    try:
        result = audit()
        encoded = (json.dumps(result, ensure_ascii=False, indent=2) + "\n").encode("utf-8")
        sha = _digest(encoded)
        if args:
            out = Path(args[1])
            if not out.is_absolute():
                out = ROOT / out
            out.parent.mkdir(parents=True, exist_ok=True)
            out.write_bytes(encoded)
        v = result["observed_outputs"]["values"]
        print(f"OK {SCHEMA}: selftest_records=1 trace_records=0 polls={v['polls']} "
              f"direct_F6_nonzero={v['direct']['191']['nonzero_changes']} "
              f"direct_F9_nonzero={v['direct']['194']['nonzero_changes']} json_sha256={sha}")
        return 0
    except (OSError, ValueError, KeyError, IndexError, ET.ParseError) as exc:
        print(f"FAIL {SCHEMA}: {type(exc).__name__}: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
