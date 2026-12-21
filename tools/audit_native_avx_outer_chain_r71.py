#!/usr/bin/env python3
"""Audit the R71 AVX outer filter/period chain against a frozen native trace.

This is a diagnostic readback audit, not a native producer or a production
replacement. It uses only the Python standard library. The vendor DLL is read
as evidence, never loaded, patched, or executed by this program.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import struct
import sys
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[2]
ARCHIVE = ROOT / "analysis" / "native_avx_outer_chain_r71"
VENDOR = ROOT / "Vibraimage_SDK" / "run" / "ViEngineAVX.dll"
SCHEMA = "vibra.native-avx-outer-chain-audit-r71/v1"

PINS = {
    "avx_outer_trace.tsv": (970005, "fc2c5bad5f80846331762a3c43d4b0e38b355f4716625e9bfa2112ac02c8c6b2"),
    "live.tsv": (2962217, "9d9c7525d8452fca4253eaf320d743e13c0cb100ebfa16b9c8c258e253ebb0b8"),
    "native_M.xml": (715170, "4ccede65d596e097f45908ff2cafefe9a36a7ebedad4012f4dce52eadcd88628"),
    "native_hist_h_callback_stream.txt": (101014, "e97649eb6d49dae73b2a3f4c209989c370e4339cabae00c07d72aa1d04981c44"),
    "native_var_events.csv": (65996, "fb504bb435496ee4b5cae9cb7ff6c842258614a7371c677cb404b47cc7298720"),
    "probe.log": (38170, "d744fa4980bb5ae1970bc129af7d313e9b13539f1ef0c2e06afd51bae09dd73e"),
    "native_avx_outer_probe.cpp": (24953, "0337ac47fe6f6216901596d7408ddda59686019150fa8e04704a0f9b97431a15"),
}
AVX_PIN = (5110784, "29bbebf414c56d54c11b834ad9cee6aef227614476c13feb9fb6cfa060887d5f")
STIMULUS_PIN = (45766482, "8e38a77b3384bebe977da6f0c19941d85eaca9a94fff1551bc68cc52343fbe22")

TRACE_HEADER = [
    "sequence", "qpc", "kind", "x0_bits", "x0_f32", "x1_bits", "x1_f32",
    "tid", "rcx", "rdx", "r8", "r9", "rax", "rsp", "caller_return",
    "native_time_bits", "rcx_words_hex", "state_words_hex",
]
LIVE_HEADER = ["poll", "ms", "id", "sub_id", "bits", "f32", "time", "progress", "nframe", "ready"]
TAPS_BITS = [0x3F2391F2, 0xBFA391F2, 0x3F2391F2, 0xBF924D2F, 0x3ED35ABB]
FLT_MAX_BITS = 0x7F7FFFFF
FLT_MAX = struct.unpack("<f", struct.pack("<I", FLT_MAX_BITS))[0]
RINGS = 100
PUBLISHING_KEY = 1
RESET_CALL = 4

# Prefixes read from the pinned vendor image. They locate the observed sites in
# the file; the dynamic register/state comparisons below do the replay checks.
STATIC_PREFIXES = {
    "caller_entry_0x3832c0": (0x3832C0, "48895c241048896c2418488974242041564881ec80000000"),
    "first_filter_return_0x383357": (0x383357, "c5f828c8"),
    "second_filter_return_0x383364": (0x383364, "488b95300c0000"),
    "filter_entry_0x2d5560": (0x2D5560, "837908007505c5f828c1c3"),
    "ring_average_0x383970": (0x383970, "4883ec28488b81300c0000"),
    "ring_sigma_0x383760": (0x383760, "48895c240857448b592833db8bd3448bcbc5fa101dfbcb11"),
    "flt_max_0x4a0374": (0x4A0374, "ffff7f7f"),
    "binary64_one_0x3a2d18": (0x3A2D18, "000000000000f03f"),
    "binary32_one_0x3a2250": (0x3A2250, "0000803f"),
    "binary32_ten_0x4a535c": (0x4A535C, "00002041"),
}


class AuditError(ValueError):
    pass


def _need(condition: bool, message: str) -> None:
    if not condition:
        raise AuditError(message)


def _f32(x: float) -> float:
    return struct.unpack("<f", struct.pack("<f", x))[0]


def _bits32(x: float) -> int:
    return struct.unpack("<I", struct.pack("<f", x))[0]


def _from_bits32(bits: int) -> float:
    return struct.unpack("<f", struct.pack("<I", bits))[0]


def _add(a: float, b: float) -> float:
    return _f32(_f32(a) + _f32(b))


def _sub(a: float, b: float) -> float:
    return _f32(_f32(a) - _f32(b))


def _mul(a: float, b: float) -> float:
    return _f32(_f32(a) * _f32(b))


def _div(a: float, b: float) -> float:
    return _f32(_f32(a) / _f32(b))


def _sum32(values: list[float]) -> float:
    total = 0.0
    for value in values:
        total = _add(total, value)
    return total


def _bits64(x: float) -> int:
    return struct.unpack("<Q", struct.pack("<d", x))[0]


def _double_from_words(low: int, high: int) -> float:
    return struct.unpack("<d", struct.pack("<II", low, high))[0]


def _sha(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _file_pin(path: Path, pin: tuple[int, str], label: str) -> bytes:
    _need(path.is_file(), f"missing {label}: {path}")
    data = path.read_bytes()
    _need(len(data) == pin[0], f"{label} byte length differs from pin")
    _need(_sha(data) == pin[1], f"{label} SHA-256 differs from pin")
    return data


def _verify_pins(root: Path, archive: Path, vendor: Path | None = None) -> dict[str, bytes]:
    root = Path(root)
    archive = Path(archive)
    vendor = Path(vendor) if vendor is not None else root / "Vibraimage_SDK" / "run" / "ViEngineAVX.dll"
    files = {name: _file_pin(archive / name, pin, name) for name, pin in PINS.items()}
    files["ViEngineAVX.dll"] = _file_pin(vendor, AVX_PIN, "ViEngineAVX.dll")
    stimulus = root / "report_video" / "sxt_640x480.avi"
    _file_pin(stimulus, STIMULUS_PIN, "sxt_640x480.avi")
    return files


def _pe_rva_bytes(image: bytes, rva: int, size: int) -> bytes:
    """Translate an RVA using the pinned image's PE section table."""
    _need(len(image) > 0x100 and image[:2] == b"MZ", "not a PE image")
    pe = struct.unpack_from("<I", image, 0x3C)[0]
    _need(image[pe:pe + 4] == b"PE\0\0", "missing PE signature")
    nsections = struct.unpack_from("<H", image, pe + 6)[0]
    optsize = struct.unpack_from("<H", image, pe + 20)[0]
    table = pe + 24 + optsize
    for i in range(nsections):
        off = table + i * 40
        virtual_size, va, raw_size, raw = struct.unpack_from("<IIII", image, off + 8)
        if va <= rva and rva + size <= va + max(virtual_size, raw_size):
            start = raw + rva - va
            end = start + size
            _need(end <= len(image), "RVA maps beyond image")
            return image[start:end]
    raise AuditError(f"unmapped RVA 0x{rva:x}")


def _audit_vendor(image: bytes) -> dict[str, Any]:
    _need(_sha(image) == AVX_PIN[1] and len(image) == AVX_PIN[0], "wrong AVX image")
    checks: dict[str, Any] = {}
    for label, (rva, expected_hex) in STATIC_PREFIXES.items():
        actual = _pe_rva_bytes(image, rva, len(bytes.fromhex(expected_hex)))
        _need(actual.hex() == expected_hex, f"vendor bytes differ at {label}")
        checks[label] = {"rva": f"0x{rva:x}", "prefix_hex": expected_hex}
    return {"sha256": AVX_PIN[1], "bytes": AVX_PIN[0], "static_prefix_checks": checks}


def _parse_trace(text: str) -> dict[str, Any]:
    lines = text.splitlines()
    _need(bool(lines) and lines[0].split("\t") == TRACE_HEADER, "unexpected trace header")
    rows = []
    for number, line in enumerate(lines[1:], 2):
        cols = line.split("\t")
        _need(len(cols) == len(TRACE_HEADER), f"trace column count at line {number}")
        try:
            row = {name: cols[i] for i, name in enumerate(TRACE_HEADER)}
            for name in ("sequence", "qpc", "kind", "x0_bits", "x1_bits", "tid", "rcx",
                         "rdx", "r8", "r9", "rax", "rsp", "caller_return", "native_time_bits"):
                row[name] = int(row[name])
            for name in ("x0", "x1"):
                bits = row[f"{name}_bits"]
                _need(0 <= bits <= 0xFFFFFFFF, f"{name} bits range at line {number}")
                value = float(row[f"{name}_f32"])
                _need(_bits32(value) == bits, f"{name} bits/text mismatch at line {number}")
                row[name] = _from_bits32(bits)
            for name in ("rcx_words_hex", "state_words_hex"):
                words = row[name].split(",")
                _need(len(words) == (24 if name == "rcx_words_hex" else 32), f"{name} width at line {number}")
                row[name.removesuffix("_hex")] = [int(word, 16) for word in words]
                _need(all(0 <= word <= 0xFFFFFFFF for word in row[name.removesuffix("_hex")]), "dword range")
        except (ValueError, OverflowError) as exc:
            raise AuditError(f"malformed trace line {number}: {exc}") from exc
        rows.append(row)
    _need(len(rows) > 0 and len(rows) % 3 == 0, "trace is not a nonempty list of triples")
    calls = []
    tids = set()
    for i in range(0, len(rows), 3):
        triple = rows[i:i + 3]
        _need([r["kind"] for r in triple] == [0, 1, 2], f"non triple at call {i // 3}")
        _need([r["sequence"] for r in triple] == [i, i + 1, i + 2], "nonconsecutive sequence")
        _need(len({r["tid"] for r in triple}) == 1, "thread changed inside triple")
        tids.update(r["tid"] for r in triple)
        entry, first, second = triple
        _need(entry["qpc"] < first["qpc"] < second["qpc"], "nonmonotone QPC triple")
        _need(entry["x0_bits"] == 0, "outer entry XMM0 is not zero")
        _need(first["x0_bits"] == entry["x1_bits"], "first filter did not pass input through")
        _need(first["x1_bits"] == entry["x1_bits"], "first filter changed XMM1 unexpectedly")
        _need(entry["rcx"] + 0x70 == first["rcx"] and entry["rcx"] + 0x28 == second["rcx"], "filter object offsets")
        _need(first["state_words"] == second["state_words"], "outer state changed between filter observations")
        _need(first["rcx_words"][2:4] == [0, 0x100], "first filter is not the observed bypass configuration")
        _need(first["rcx_words"][4:12] == [0] * 8, "unexpected first-filter outputs, taps, or histories")
        w = second["rcx_words"]
        _need(w[2:4] == [10, 0x101], "second filter is not the observed active configuration")
        _need(w[4] == second["x0_bits"] and w[11] == second["x0_bits"], "second-filter stored output differs from XMM0")
        _need((w[5], w[6], w[7], w[9], w[10]) == tuple(TAPS_BITS), "captured active taps differ from expected bits")
        _need(w[8] == 0x3F800000, "unexpected +0x20 word")
        raw_time_bits = entry["native_time_bits"]
        _need(0 <= raw_time_bits <= 0xFFFFFFFFFFFFFFFF, "native time word range")
        t = struct.unpack(">d", raw_time_bits.to_bytes(8, "big"))[0]
        _need(math.isfinite(t), "nonfinite native time")
        calls.append({
            "input_bits": entry["x1_bits"], "input": entry["x1"],
            "actual_output_bits": second["x0_bits"], "actual_output": second["x0"],
            "t": t, "state_words": first["state_words"], "rcx_words": w,
        })
    _need(len(tids) == 1, "more than one thread in trace")
    _need(all(rows[i]["qpc"] < rows[i + 1]["qpc"] for i in range(len(rows) - 1)), "QPC not strictly increasing")
    _need(len({r["caller_return"] for r in rows if r["kind"] == 0}) == 1, "entry caller return varies")
    _need(len({r["rcx"] for r in rows if r["kind"] == 0}) == 1, "entry receiver varies")
    _need(all(c["t"] >= 0 for c in calls), "negative native time")
    _need(all(calls[i]["t"] < calls[i + 1]["t"] for i in range(len(calls) - 1)), "native time not increasing")
    return {"calls": calls, "rows": len(rows), "tid": sorted(tids)[0]}


def _filter_first_second(calls: list[dict[str, Any]]) -> list[int]:
    """Active first-order-stage bypass; second stage is the captured biquad."""
    x1 = x2 = y1 = y2 = 0.0
    outputs = []
    for call in calls:
        w = call["rcx_words"]
        a0, a1, a2, b1, b2 = (_from_bits32(w[k]) for k in (5, 6, 7, 9, 10))
        x = call["input"]
        t0 = _mul(x, a0)
        t1 = _mul(x1, a1)
        t2 = _mul(y1, b1)
        left = _add(_sub(t1, t2), t0)
        t3 = _mul(x2, a2)
        t4 = _mul(y2, b2)
        right = _sub(t3, t4)
        y = _add(right, left)
        x2, x1, y2, y1 = x1, x, y1, y
        outputs.append(_bits32(y))
    return outputs


def _new_tracker() -> dict[str, Any]:
    return {"bank": [[FLT_MAX] * RINGS, [FLT_MAX] * RINGS], "cursor": 0, "sum": 0.0,
            "count": 0, "writes": 0, "last": 0.0, "prevzero": 0.0, "prevtime": 0.0}


def _insert(st: dict[str, Any], key: int, value: float) -> int:
    if value != FLT_MAX:
        st["sum"] = _add(st["sum"], value)
        st["count"] += 1
    bank = st["bank"][key]
    cursor = st["cursor"]
    old = bank[cursor]
    if old != FLT_MAX:
        st["count"] -= 1
        st["sum"] = _sub(st["sum"], old)
    bank[cursor] = value
    cursor += 1
    if cursor == RINGS:
        cursor = 0
    st["cursor"] = cursor
    st["writes"] += 1
    if st["count"] == 0:
        return 0
    return _bits32(_div(st["sum"], float(st["count"])))


def _sigma_bits(bank: list[float]) -> int:
    valid = [v for v in bank if v != FLT_MAX]
    n = len(valid)
    if n == 0:
        return 0
    mean = _div(_sum32(valid), float(n))
    squares: list[float] = []
    for value in valid:
        diff = _sub(mean, value)
        squares.append(_mul(diff, diff))
    variance = _div(_sum32(squares), float(n))
    return _bits32(_f32(math.sqrt(variance)))


def _replay_tracker(calls: list[dict[str, Any]], y_bits: list[int]) -> dict[str, Any]:
    st = _new_tracker()
    publications: list[dict[str, int]] = []
    checks = {"last": 0, "prevtime": 0, "prevzero": 0, "shared_state": 0}

    def check_pre(call: dict[str, Any], index: int) -> None:
        w = call["state_words"]
        _need(w[0] == _bits32(st["last"]), f"native last_filtered differs before call {index}")
        checks["last"] += 1
        if index >= 1:
            pt = _double_from_words(w[4], w[5])
            _need(_bits64(pt) == _bits64(st["prevtime"]), f"native previous sample differs before call {index}")
            checks["prevtime"] += 1
        if index >= RESET_CALL + 1:
            pz = _double_from_words(w[2], w[3])
            _need(_bits64(pz) == _bits64(st["prevzero"]), f"native previous zero differs before call {index}")
            checks["prevzero"] += 1
        expected = [st["cursor"], _bits32(st["sum"]), st["writes"], st["count"]]
        _need(w[6:10] == expected, f"native shared cursor/sum/writes/count differ before call {index}: {w[6:10]} vs {expected}")
        checks["shared_state"] += 1

    for i, call in enumerate(calls):
        if i == RESET_CALL:
            st = _new_tracker()
            st["prevzero"] = call["t"]
        check_pre(call, i)
        y = _from_bits32(y_bits[i])
        t = call["t"]
        if y == 0.0:
            _insert(st, 0, FLT_MAX)
            _insert(st, 1, FLT_MAX)
        elif y <= 0.0 or st["last"] >= 0.0 or t <= st["prevzero"]:
            if t <= st["prevzero"] or math.isnan(st["prevzero"]):
                st["prevzero"] = t
            _insert(st, 0, FLT_MAX)
            _insert(st, 1, FLT_MAX)
        else:
            magnitude = _from_bits32(_bits32(abs(st["last"])))
            delta = _sub(y, st["last"])
            fraction = struct.unpack("<d", struct.pack("<d", _div(magnitude, delta)))[0]
            crossing = (1.0 - fraction) * st["prevtime"] + fraction * t
            period = _f32(crossing - st["prevzero"])
            st["prevzero"] = crossing
            period_bits = _bits32(period)
            first_return = _insert(st, 0, period)
            first_value = _from_bits32(first_return)
            second_return = _insert(st, 1, first_value)
            bank0_sigma = _sigma_bits(st["bank"][0])
            bank1_sigma = _sigma_bits(st["bank"][1])
            scaled = _sig_scale(bank1_sigma)
            publications.append({"call": i, "191": first_return, "192": bank0_sigma,
                                  "193": period_bits, "194": scaled, "second_return": second_return})
        st["last"] = y
        st["prevtime"] = t
    # The last write must be mirrored in the next observation; there is no next
    # call in this capture, so the post-state is checked by its four outputs.
    return {"publications": publications, "checks": checks}


def _sig_scale(bits: int) -> int:
    scaled = _mul(_from_bits32(bits), _from_bits32(0x41200000))
    one = _from_bits32(0x3F800000)
    return _bits32(scaled) if scaled < one else _bits32(one)


def _parse_live(text: str) -> dict[int, list[int]]:
    lines = text.splitlines()
    _need(bool(lines) and lines[0].split("\t") == LIVE_HEADER, "unexpected live header")
    rows = []
    for i, line in enumerate(lines[1:], 2):
        cols = line.split("\t")
        _need(len(cols) == len(LIVE_HEADER), f"live column count at line {i}")
        try:
            rows.append({"poll": int(cols[0]), "ms": int(cols[1]), "id": int(cols[2]),
                         "bits": int(cols[4]), "text": float(cols[5])})
        except ValueError as exc:
            raise AuditError(f"malformed live line {i}: {exc}") from exc
    _need(len(rows) % 8 == 0 and len(rows) > 0, "live table is not a list of eight targets per poll")
    for p in range(len(rows) // 8):
        grp = rows[p * 8:(p + 1) * 8]
        _need(all(r["poll"] == p for r in grp), "nonconsecutive poll")
        _need([r["id"] for r in grp[:4]] == [191, 192, 193, 194], "unexpected direct target order")
        _need(all(grp[k]["ms"] <= grp[k + 1]["ms"] for k in range(7)), "decreasing ms in poll")
        if p:
            _need(rows[(p - 1) * 8]["ms"] <= grp[0]["ms"], "decreasing ms between polls")
    for r in rows[:4]:
        _need(r["bits"] == _bits32(r["text"]), f"live bits/text mismatch at target {r['id']}")
    result: dict[int, list[int]] = {191: [], 192: [], 193: [], 194: []}
    previous = {key: None for key in result}
    changes: dict[int, list[int]] = {key: [] for key in result}
    for grp in range(len(rows) // 8):
        for j in range(4):
            r = rows[grp * 8 + j]
            key = r["id"]
            if previous[key] is None:
                _need(r["bits"] == 0, "direct getter does not start at zero")
                previous[key] = 0
            elif r["bits"] != previous[key]:
                changes[key].append(r["bits"])
                previous[key] = r["bits"]
    return {"changes": changes, "polls": len(rows) // 8}


def evaluate(root: Path = ROOT, archive: Path = ARCHIVE, vendor: Path | None = None,
             check_pins: bool = True) -> dict[str, Any]:
    root, archive = Path(root), Path(archive)
    vendor = Path(vendor) if vendor is not None else root / "Vibraimage_SDK" / "run" / "ViEngineAVX.dll"
    if check_pins:
        files = _verify_pins(root, archive, vendor)
    else:
        files = {name: (archive / name).read_bytes() for name in PINS}
        files["ViEngineAVX.dll"] = vendor.read_bytes()
    vendor_info = _audit_vendor(files["ViEngineAVX.dll"])
    trace = _parse_trace(files["avx_outer_trace.tsv"].decode("ascii"))
    calls = trace["calls"]
    y_bits = _filter_first_second(calls)
    filter_exact = sum(y == c["actual_output_bits"] for y, c in zip(y_bits, calls))
    _need(filter_exact == len(calls), f"filter replay differs: {filter_exact}/{len(calls)}")
    tracker = _replay_tracker(calls, y_bits)
    pubs = tracker["publications"]
    _need(len(pubs) == 230, f"unexpected publication count {len(pubs)}")
    live = _parse_live(files["live.tsv"].decode("ascii"))
    comparison: dict[str, Any] = {}
    for key in ("191", "192", "193", "194"):
        predicted = [p[key] for p in pubs]
        observed = live["changes"][int(key)]
        if key in ("192", "194"):
            _need(predicted[0] == 0, f"{key} first publication was not zero")
            predicted = predicted[1:]
        _need(len(observed) == len(predicted), f"{key} native change/publication count differs")
        exact = sum(a == b for a, b in zip(observed, predicted))
        _need(exact == len(predicted), f"{key} native change sequence differs: {exact}/{len(predicted)}")
        comparison[key] = {"native_changes": len(observed), "exact": exact, "length": len(predicted)}
    outputs = {key: [f"{p[key]:08x}" for p in pubs] for key in ("191", "192", "193", "194")}
    return {
        "schema": SCHEMA,
        "scope": "readback-only replay of already-running AVX observations; not a producer or native XML certification",
        "inputs": {"archive_pins": {k: {"bytes": v[0], "sha256": v[1]} for k, v in PINS.items()}, "avx_pin": {"bytes": AVX_PIN[0], "sha256": AVX_PIN[1]}, "stimulus_pin": {"bytes": STIMULUS_PIN[0], "sha256": STIMULUS_PIN[1]}},
        "vendor": vendor_info,
        "trace": {"rows": trace["rows"], "calls": len(calls), "thread": trace["tid"], "kind_triples": len(calls), "native_time_min": calls[0]["t"], "native_time_max": calls[-1]["t"], "first_stage_passthrough": len(calls), "active_taps_bits_hex": [f"{x:08x}" for x in TAPS_BITS], "filter_exact": filter_exact, "filter_total": len(calls), "reset_call_index": RESET_CALL, "pre_state_checks": tracker["checks"], "publications": len(pubs)},
        "replay": {"output_bits_hex": outputs},
        "comparison": comparison,
        "limits": ["The replay is demonstrated for this pinned AVX run and observed configuration only.", "The reset at call index 4 and physical ring origin 0 are inferred from captured pre-state and validated by all 509 filter outputs and all four getter sequences; arbitrary warmup sequences are not claimed tested.", "The comparison uses getter change runs, not an individual poll-to-publication timestamp match; polling can miss intermediate publications, but all 230 observed publications in this run are matched.", "The two-stage periodic biquad is identified here, not the image-to-input computation or the histogram accumulation."],
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    try:
        result = evaluate()
        encoded = (json.dumps(result, indent=2, ensure_ascii=True) + "\n").encode("utf-8")
        if args.output:
            args.output.parent.mkdir(parents=True, exist_ok=True)
            args.output.write_bytes(encoded)
        c = result["comparison"]
        print("OK " + SCHEMA + f": calls={result['trace']['calls']} filter={result['trace']['filter_exact']}/{result['trace']['filter_total']} publications={result['trace']['publications']} direct191={c['191']['exact']}/{c['191']['length']} direct193={c['193']['exact']}/{c['193']['length']} direct192={c['192']['exact']}/{c['192']['length']} direct194={c['194']['exact']}/{c['194']['length']} json_sha256={_sha(encoded)}")
        return 0
    except AuditError as exc:
        print(f"AUDIT FAILED: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
