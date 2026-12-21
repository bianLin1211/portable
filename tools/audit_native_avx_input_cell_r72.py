#!/usr/bin/env python3
"""Read-only audit of R72: the AVX outer scalar already exists in a native cell.

This does not compute a factor, produce XML, or load any vendor DLL.  It only
checks archived byte streams captured by the opt-in R72 diagnostic.  The new
evidence is narrow: at all 509 observed outer entries, XMM1 equals the float32
in the context's configuration cell; the archived group-183 getter series has
those same 509 nonzero values in order, followed by one distinct terminal value.
Polling is asynchronous and can observe raw zero placeholders; no zero write
inside the engine is inferred from a getter returning zero.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ARCHIVE = ROOT / "analysis" / "native_avx_input_cell_r72"
SCHEMA = "vibra.native-avx-input-cell-audit-r72/v1"

EVIDENCE = {
    "capture.json": (3171, "4484c5e72d3aa50175a035be3939fe4dcb7ea7fce9ea51d57f0068cf8f68d3e6"),
    "native_input_cell_probe.cpp": (25737, "830e26e225caaac09b5b80cea48bfc2c31c767794c8b9ed4662717a5c9a0f09e"),
    "avx_outer_trace.tsv": (992446, "cdd0b914a71d877dd8b88cac12dbf16310102c8e8b48e1698b15f5ee7e9edf92"),
    "live.tsv": (4112161, "03b13d19e68daac47c203b412ebd2609ff6df577e7d55d8c7c18a442d8e99bc6"),
    "native_M.xml": (716315, "6982e362dab6c6ac025f1fa790fe4b8f78859acb56aa7c6b355967e01a5f7439"),
    "native_hist_h_callback_stream.txt": (101014, "cafd88411f69fa61d321d616413f982c760eab67c8429f4dcbb695191567ad7b"),
    "native_var_events.csv": (65995, "6db1a67a6a9d778ae5d6129c8f8e6cfec2022ec9ae72e35f0b9c38e48dbc3335"),
    "probe.log": (38116, "63a5a2caf7857a4735bb7fd78237ac701c0c5f9d7eaf744e345b1a45d1076934"),
}
VENDOR_PINS = {
    "Vibraimage_SDK/run/ViEngineAVX.dll": (5110784, "29bbebf414c56d54c11b834ad9cee6aef227614476c13feb9fb6cfa060887d5f"),
    "analysis/native_f6f9_time_windows_r58/stimulus.avi": (9364974, "88d46c015d0049d4b221940ca59a439faeafbed1e72d81b53bfe216d4b2d905f"),
}
TRACE_HEADER = ["sequence", "qpc", "kind", "x0_bits", "x0_f32", "x1_bits", "x1_f32", "tid", "rcx", "rdx", "r8", "r9", "rax", "rsp", "caller_return", "native_time_bits", "rcx_words_hex", "state_words_hex", "input_table", "input_cell_bits", "input_cell_f32"]
LIVE_HEADER = ["poll", "ms", "id", "sub_id", "bits", "f32", "time", "progress", "nframe", "ready"]
LIVE_TARGETS = [(191, 0), (192, 0), (193, 0), (194, 0), (10009, 191), (10009, 192), (10009, 193), (10009, 194), (10009, 183), (10009, 184), (10009, 185)]


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def f32(bits: int) -> float:
    return struct.unpack("<f", struct.pack("<I", bits))[0]


def bits_of(value: float) -> int:
    return struct.unpack("<I", struct.pack("<f", value))[0]


def printed_f32(text: str, bits: int) -> bool:
    value = float(text)
    return math.isfinite(value) and bits_of(value) == bits


def verify_pins(root: Path = ROOT, archive: Path = ARCHIVE) -> dict:
    result = {}
    for name, (size, digest) in EVIDENCE.items():
        data = (archive / name).read_bytes()
        if len(data) != size or sha256(data) != digest:
            raise ValueError(f"pinned evidence changed: {name}")
        result[name] = {"bytes": size, "sha256": digest}
    for name, (size, digest) in VENDOR_PINS.items():
        data = (root / name).read_bytes()
        if len(data) != size or sha256(data) != digest:
            raise ValueError(f"pinned vendor/reference input changed: {name}")
        result[name] = {"bytes": size, "sha256": digest}
    return result


def parse_trace(text: str, log_text: str) -> dict:
    lines = text.splitlines()
    if not lines or lines[0].split("\t") != TRACE_HEADER:
        raise ValueError("R72 trace header differs from the frozen 21-column header")
    rows = []
    for number, line in enumerate(lines[1:], 1):
        cols = line.split("\t")
        if len(cols) != len(TRACE_HEADER):
            raise ValueError(f"trace column count at row {number}")
        if int(cols[0]) != number - 1:
            raise ValueError("trace sequence is not contiguous")
        rows.append(dict(zip(TRACE_HEADER, cols)))
    if len(rows) != 1527:
        raise ValueError("expected 1527 trace rows")
    qpc = [int(r["qpc"]) for r in rows]
    if any(a >= b for a, b in zip(qpc, qpc[1:])):
        raise ValueError("trace QPC not strictly increasing")
    kinds = [int(r["kind"]) for r in rows]
    if kinds != [k for _ in range(509) for k in (0, 1, 2)]:
        raise ValueError("trace is not 509 ordered entry/second-filter/first-filter triplets")
    if len({r["tid"] for r in rows}) != 1:
        raise ValueError("trace unexpectedly spans threads")
    entries = [r for r in rows if r["kind"] == "0"]
    inputs, cells, tables, cells_f32_text = [], [], [], []
    for r in entries:
        x1 = int(r["x1_bits"])
        cell = int(r["input_cell_bits"])
        if not (0 <= x1 < 2**32 and 0 <= cell < 2**32):
            raise ValueError("trace float bits outside uint32")
        if not printed_f32(r["x1_f32"], x1) or not printed_f32(r["input_cell_f32"], cell):
            raise ValueError("trace text and binary32 input differ")
        if x1 != cell:
            raise ValueError("outer XMM1 differs from the configured context cell")
        if not math.isfinite(f32(x1)):
            raise ValueError("non-finite observed outer input")
        table = int(r["input_table"])
        if table == 0 or int(r["r8"]) != 0:
            raise ValueError("trace context/table does not identify context zero")
        inputs.append(x1)
        cells.append(cell)
        tables.append(table)
        cells_f32_text.append(float(r["input_cell_f32"]))
    if len(set(tables)) != 1 or len(set(inputs)) != 182:
        raise ValueError("unexpected table count or distinct raw input count")
    runs = []
    for value in inputs:
        if not runs or runs[-1][0] != value:
            runs.append([value, 1])
        else:
            runs[-1][1] += 1
    if len(runs) != 509:
        raise ValueError("expected every consecutive raw input to differ in this run")
    for text in ("entry_trace records=1527", "finished polls=6051 start=1 pulsed=1 session_started=1 M=716315 HIST_H_calls=1629 HIST_H_bytes=101014"):
        if text not in log_text:
            raise ValueError(f"probe log lacks captured run marker: {text}")
    if "module after_start ViEngineAVX.dll" not in log_text:
        raise ValueError("probe log does not identify ViEngineAVX.dll after Start")
    for tag, original in (("site0=3683008/original=00000048", "site0"), ("site1=3683159/original=000000c5", "site1"), ("site2=3683172/original=00000048", "site2")):
        if tag not in log_text:
            raise ValueError(f"missing installed patch marker for {original}")
    return {"rows": len(rows), "calls": len(entries), "entry_xmm1_bits": [f"{x:08x}" for x in inputs], "xmm1_equals_cell_per_call": 509, "distinct_raw_inputs": len(set(inputs)), "consecutive_runs": len(runs), "all_inputs_distinct_from_previous": True, "input_table_decimal": tables[0], "first_input_bits": f"{inputs[0]:08x}", "last_input_bits": f"{inputs[-1]:08x}"}


def parse_live(text: str) -> dict:
    lines = text.splitlines()
    if not lines or lines[0].split("\t") != LIVE_HEADER:
        raise ValueError("live header differs from frozen schema")
    rows = []
    for number, line in enumerate(lines[1:], 1):
        cols = line.split("\t")
        if len(cols) != len(LIVE_HEADER):
            raise ValueError(f"live column count at row {number}")
        rows.append(dict(zip(LIVE_HEADER, cols)))
    if len(rows) != 6051 * len(LIVE_TARGETS):
        raise ValueError("live row count is not 6051 polls times 11 targets")
    by_target = {key: [] for key in LIVE_TARGETS}
    by_poll = {}
    for r in rows:
        poll = int(r["poll"])
        target = (int(r["id"]), int(r["sub_id"]))
        if target not in by_target or not (0 <= poll < 6051):
            raise ValueError("live target or poll number out of range")
        bits = int(r["bits"])
        if not 0 <= bits < 2**32:
            raise ValueError("live bits outside uint32")
        value = float(r["f32"])
        if math.isfinite(value):
            if bits_of(value) != bits:
                raise ValueError(f"live text/bits mismatch for target {target} poll {poll}")
        elif bits != 0x7fc00000 and not (bits & 0x7f800000 == 0x7f800000 and bits & 0x007fffff):
            raise ValueError("non-finite printed text is not a binary32 NaN/Inf representation")
        by_target[target].append((poll, int(r["ms"]), bits, value))
        by_poll.setdefault(poll, []).append(target)
    for poll, targets in by_poll.items():
        if targets != LIVE_TARGETS:
            raise ValueError(f"target ledger/order missing at poll {poll}")
    if len(by_poll) != 6051:
        raise ValueError("live poll sequence is incomplete")
    for target, values in by_target.items():
        if len(values) != 6051 or [p for p, *_ in values] != list(range(6051)):
            raise ValueError(f"target polls not contiguous: {target}")
        if any(a[1] > b[1] for a, b in zip(values, values[1:])):
            raise ValueError(f"target timestamps decrease: {target}")

    def runs(values):
        out = []
        for _, ms, bits, _ in values:
            if not out or out[-1]["bits"] != f"{bits:08x}":
                out.append({"first_ms": ms, "bits": f"{bits:08x}", "value": f32(bits)})
        return out

    direct = {}
    for target in LIVE_TARGETS[:4]:
        seq = runs(by_target[target])
        direct[f"{target[0]}.{target[1]}"] = {"observed_runs_including_initial_zero": len(seq), "observed_nonzero_runs": sum(x["bits"] != "00000000" for x in seq), "first_bits": seq[0]["bits"], "first_nonzero_bits": next(x["bits"] for x in seq if x["bits"] != "00000000"), "last_bits": seq[-1]["bits"]}
    seq183 = runs(by_target[(10009, 183)])
    zero_runs = [i for i, x in enumerate(seq183) if x["bits"] == "00000000"]
    nonzero = [x["bits"] for x in seq183 if x["bits"] != "00000000"]
    if len(seq183) != 512 or zero_runs != [0, 5] or len(nonzero) != 510:
        raise ValueError("group-183 run ledger differs from the captured asynchronous observations")
    return {"rows": len(rows), "polls": len(by_poll), "targets": len(LIVE_TARGETS), "direct": direct, "group183": {"observed_runs_including_zeros": len(seq183), "zero_run_indices_zero_based": zero_runs, "nonzero_runs": len(nonzero), "nonzero_run_bits": nonzero}}


def evaluate(root: Path = ROOT, archive: Path = ARCHIVE, check_pins: bool = True) -> dict:
    pins = verify_pins(root, archive) if check_pins else {}
    trace_text = (archive / "avx_outer_trace.tsv").read_text(encoding="utf-8")
    live_text = (archive / "live.tsv").read_text(encoding="utf-8")
    log_text = (archive / "probe.log").read_text(encoding="utf-8", errors="replace")
    trace = parse_trace(trace_text, log_text)
    live = parse_live(live_text)
    raw = trace["entry_xmm1_bits"]
    sequence = live["group183"]["nonzero_run_bits"]
    if len(raw) != 509 or len(sequence) != 510:
        raise ValueError("ordered input/getter cardinality changed")
    if sequence[:509] != raw:
        first = next((i for i, (a, b) in enumerate(zip(raw, sequence)) if a != b), None)
        raise ValueError(f"group-183 ordered raw sequence differs from outer inputs at index {first}")
    if sequence[509] in set(raw):
        raise ValueError("terminal extra group-183 value unexpectedly repeats a raw input")
    return {
        "schema": SCHEMA,
        "scope": "read-only correlation of one archived native AVX observation run; diagnostic only, not a producer or native XML certification",
        "verified_pins": pins,
        "trace": trace,
        "live": live,
        "relationships": {"outer_xmm1_equals_context_input_cell": {"exact_calls": 509, "total_calls": 509}, "group183_ordered_nonzero_values": {"matched_outer_raw_inputs": 509, "outer_calls": 509, "extra_terminal_bits": sequence[509], "extra_terminal_value": f32(int(sequence[509], 16)), "extra_terminal_is_not_a_raw_input": True}, "interpretation_limit": "Identity of an already-stored f32 with a getter is not a derivation of that f32 from pixels or a formula for the terminal normalized/derived value."},
        "limits": ["The AVX function consumes the observed XMM1; R72 does not locate the producer that writes the context cell.", "group183 is a polled publish/getter series, not a frame bus. The two zero runs include asynchronous leading/transient observations; they do not establish engine-side zero writes.", "Raw R72 observations do not supply the general F1X pixel algorithm, the terminal derived-value rule, report normalization, F9 raw derivation, or histH bins.", "Only this Windows AVX DLL/hardware path/configuration is measured. Production XML remains uncertified."],
    }


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--output", type=Path)
    a = ap.parse_args()
    try:
        result = evaluate()
        payload = json.dumps(result, indent=2, ensure_ascii=False) + "\n"
        if a.output:
            a.output.parent.mkdir(parents=True, exist_ok=True)
            a.output.write_bytes(payload.encode("utf-8"))
        rel = result["relationships"]
        print(f"OK {SCHEMA}: calls={result['trace']['calls']} xmm1=cell={rel['outer_xmm1_equals_context_input_cell']['exact_calls']}/509 group183_raw_ordered={rel['group183_ordered_nonzero_values']['matched_outer_raw_inputs']}/509 terminal={rel['group183_ordered_nonzero_values']['extra_terminal_bits']} json_sha256={sha256(payload.encode('utf-8'))}")
        return 0
    except (OSError, ValueError, KeyError, StopIteration, struct.error, json.JSONDecodeError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
