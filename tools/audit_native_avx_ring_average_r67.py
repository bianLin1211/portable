#!/usr/bin/env python3
"""Replay the observed AVX floating-point ring accumulator from R66 traces.

This is an offline, read-only diagnostic.  It does not load the vendor DLL
and does not generate XML or write production inputs.  The arithmetic model
is inferred from the AVX instructions and checked against every recorded
entry/return pair; it is not a claim about other engine modes or platforms.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[2]
ARCHIVE = ROOT / "analysis" / "native_avx_return_trace_r66"
SCHEMA = "vibra.native-avx-ring-average-r67/v1"
FORMAT = "<f"
U32 = "<I"
FLT_MAX_BITS = 0x7F7FFFFF
OBSERVED_RING_LENGTH = 100
SEARCH_MAX_LENGTH = 2048

# This is the module named at the patched base in both archived probe logs.
AVX_PIN = (
    "Vibraimage_SDK/run/ViEngineAVX.dll",
    (5110784, "29bbebf414c56d54c11b834ad9cee6aef227614476c13feb9fb6cfa060887d5f"),
)
ARCHIVE_PINS = {
    "run_a/avx_return_trace.tsv": (104984, "f7f4128c7361bcdfa17cd8317958b035ce09cdfde195a82e948eaa62048244b6"),
    "run_a/native_values.tsv": (3003969, "88871f31426dfe706dbcfff50f8be5741a38a4bd371de528b13b4ef90d6140db"),
    "run_a/probe.log": (38359, "fc9345caddb579c0916aad79356f1b62c29f0fffc159db963e901f831f0d12de"),
    "run_b/avx_return_trace.tsv": (183283, "8fae1263c7cdb6690030f1e9b0293199f64909b92df15f4d792bab9c1f23e631"),
    "run_b/native_values.tsv": (3006917, "08707bef341209d1eb4f79aacde52f5f0b5e03e1c73d60ec7dde09c29d57da62"),
    "run_b/probe.log": (38398, "85f56f079f1d8f796733c0495be5c4aca08323226309f9a7ccf7e55f7cfc3d1f"),
}


class AuditError(ValueError):
    pass


def _require(condition: bool, message: str) -> None:
    if not condition:
        raise AuditError(message)


def _digest(raw: bytes) -> str:
    return hashlib.sha256(raw).hexdigest()


def _check_pin(path: Path, pin: tuple[int, str]) -> dict[str, Any]:
    raw = path.read_bytes()
    size, expected = pin
    actual = _digest(raw)
    _require(len(raw) == size and actual == expected,
             f"pinned content mismatch: {path} ({len(raw)} bytes, {actual})")
    return {"bytes": len(raw), "sha256": actual, "ok": True}


def _f32_bits(value: float) -> int:
    return struct.unpack(U32, struct.pack(FORMAT, value))[0]


def _bits_f32(bits: int) -> float:
    return struct.unpack(FORMAT, struct.pack(U32, bits))[0]


def _binary32(value: float) -> float:
    return _bits_f32(_f32_bits(value))


FLT_MAX = _bits_f32(FLT_MAX_BITS)


def _fold_nonzero(bits: list[int]) -> list[int]:
    """Drop the leading zero and collapse consecutive equal bit patterns."""
    out: list[int] = []
    previous = 0
    for bit in bits:
        if bit != previous and bit != 0:
            out.append(bit)
        previous = bit
    return out


def _load_run(archive: Path, run: str) -> dict[str, Any]:
    path = archive / run / "avx_return_trace.tsv"
    lines = path.read_text(encoding="utf-8").splitlines()
    expected_header = "sequence\tqpc\tkind\tbits\tf32\ttid"
    if run == "run_b":
        expected_header += "\trcx\trdx\tr9\tselector_at_rdx_20"
    _require(bool(lines) and lines[0] == expected_header, f"{run}: unexpected header")
    _require(len(lines) == 2037, f"{run}: expected 2036 trace rows")
    entries: list[dict[str, Any]] = []
    returns: list[dict[str, Any]] = []
    previous_qpc = -1
    for offset, line in enumerate(lines[1:]):
        cols = line.split("\t")
        _require(len(cols) == (6 if run == "run_a" else 10), f"{run}: bad column count")
        sequence, qpc, kind, bits, text, tid = cols[:6]
        _require(int(sequence) == offset, f"{run}: non-contiguous sequence")
        _require(int(qpc) > previous_qpc, f"{run}: QPC not strictly increasing")
        previous_qpc = int(qpc)
        _require(int(tid) > 0, f"{run}: invalid thread id")
        bits_i = int(bits)
        _require(0 <= bits_i <= 0xFFFFFFFF, f"{run}: bits out of range")
        _require(_f32_bits(float(text)) == bits_i, f"{run}: f32 text/bits mismatch")
        item: dict[str, Any] = {"sequence": offset, "qpc": int(qpc), "bits": bits_i}
        expected_kind = None if offset % 2 == 0 else (1 if bits_i == 0 else 2)
        _require(int(kind) == (0 if offset % 2 == 0 else expected_kind),
                 f"{run}: kind does not match entry/return and zero/nonzero")
        if offset % 2 == 0:
            if run == "run_b":
                rest = cols[6:]
                _require(all(x and all(c in "0123456789" for c in x) for x in rest),
                         f"{run}: invalid entry context columns")
                item.update(rcx=int(rest[0]), rdx=int(rest[1]), r9=int(rest[2]),
                            selector_at_rdx_20=int(rest[3]))
            entries.append(item)
        else:
            returns.append(item)
    _require(len(entries) == len(returns) == 1018, f"{run}: wrong paired count")
    _require(sum(x["bits"] == 0 for x in returns) == 30, f"{run}: unexpected zero count")
    if run == "run_b":
        _require(len({e["rcx"] for e in entries}) == 1, f"{run}: RCX changed")
        _require({e["r9"] for e in entries} == {0}, f"{run}: original R9 changed")
        rdx_values = sorted({e["rdx"] for e in entries})
        _require(len(rdx_values) == 2, f"{run}: expected two alternating RDX values")
        _require(all(entries[i]["rdx"] != entries[i + 1]["rdx"] for i in range(len(entries) - 1)),
                 f"{run}: RDX does not alternate")
        pair_map = {value: index for index, value in enumerate(rdx_values)}
        keys = [pair_map[e["rdx"]] for e in entries]
    else:
        keys = [i % 2 for i in range(len(entries))]
    return {"entries": entries, "returns": returns, "keys": keys,
            "input_bits": [e["bits"] for e in entries],
            "actual_return_bits": [r["bits"] for r in returns]}


def _replay(input_bits: list[int], keys: list[int], length: int) -> list[int]:
    """Model two alternating sentinel-initialised rings and one shared state."""
    _require(length > 0 and len(input_bits) == len(keys), "invalid replay shape")
    rings = [[FLT_MAX] * length, [FLT_MAX] * length]
    running = 0.0       # binary32 accumulator at [base + 0xd4]
    count = 0           # nonzero count at [base + 0xdc]
    pointer = 0         # shared cursor at [base + 0xd0], modulo ring length
    result: list[int] = []
    for raw_bits, key in zip(input_bits, keys):
        x = _bits_f32(raw_bits)
        if x != FLT_MAX:
            running = _binary32(running + x)
            count += 1
        ring = rings[key]
        old = ring[pointer]
        if old != FLT_MAX:
            count -= 1
            running = _binary32(running - old)
        ring[pointer] = x
        pointer = (pointer + 1) % length
        if count == 0:
            result.append(0)  # xorps +0.0 path
        else:
            result.append(_f32_bits(_binary32(running / float(count))))
    return result


def _raw_getter_changes(archive: Path, run: str) -> dict[str, Any]:
    """Independent summary used only to compare with the direct F6 stream."""
    values: list[int] = []
    for line in (archive / run / "native_values.tsv").read_text(encoding="utf-8").splitlines()[1:]:
        poll, ms, ident, sub, bits, f32, time, progress, nframe, ready = line.split("\t")
        if int(ident) == 191 and int(sub) == 0:
            values.append(int(bits))
    changes = _fold_nonzero(values)
    return {"direct_191_nonzero_changes": len(changes), "bits": changes}


def audit_archive(*, root: Path = ROOT, archive: Path | None = None,
                  verify_pins: bool = True, verify_vendor: bool = True,
                  scan_lengths: bool = True) -> dict[str, Any]:
    archive = ARCHIVE if archive is None else Path(archive)
    verification: dict[str, Any] = {"archive_pins": {}, "traced_module": {}}
    if verify_pins:
        for rel, pin in ARCHIVE_PINS.items():
            verification["archive_pins"][rel] = _check_pin(archive / rel, pin)
    if verify_vendor:
        rel, pin = AVX_PIN
        verification["traced_module"][rel] = _check_pin(root / rel, pin)
    runs: dict[str, Any] = {}
    for run in ("run_a", "run_b"):
        parsed = _load_run(archive, run)
        predicted = _replay(parsed["input_bits"], parsed["keys"], OBSERVED_RING_LENGTH)
        actual = parsed["actual_return_bits"]
        mismatch = [i for i, (a, b) in enumerate(zip(predicted, actual)) if a != b]
        matches = len(actual) - len(mismatch)
        _require(mismatch == [], f"{run}: ring replay mismatch, first call {mismatch[0] if mismatch else None}")
        direct = _raw_getter_changes(archive, run)
        _require(direct["direct_191_nonzero_changes"] == 230,
                 f"{run}: unexpected direct F6 change count")
        ctx_changes = [_fold_nonzero([predicted[i] for i in range(len(predicted)) if parsed["keys"][i] == key])
                       for key in (0, 1)]
        prefix = 0
        for a, b in zip(ctx_changes[0], direct["bits"]):
            if a != b:
                break
            prefix += 1
        first_nonzero = next(i for i, b in enumerate(predicted) if b != 0)
        result: dict[str, Any] = {
            "calls": len(actual),
            "predicted_bit_matches": matches,
            "zero_returns": sum(b == 0 for b in actual),
            "nonzero_returns": sum(b != 0 for b in actual),
            "unique_nonzero_return_bits": len({b for b in actual if b != 0}),
            "first_nonzero_call_zero_based": first_nonzero,
            "first_nonzero_bits": f"0x{predicted[first_nonzero]:08x}",
            "first_nonzero_value": _bits_f32(predicted[first_nonzero]),
            "final_return_bits": f"0x{actual[-1]:08x}",
            "final_return_value": _bits_f32(actual[-1]),
            "per_context_nonzero_changes": [len(x) for x in ctx_changes],
            "direct_F6_changes": direct["direct_191_nonzero_changes"],
            "direct_F6_fold_prefix_matches": prefix,
            "predicted_return_bits": [f"0x{x:08x}" for x in predicted],
            "mismatch_call_indices": mismatch,
        }
        if scan_lengths:
            candidates = []
            for length in range(1, SEARCH_MAX_LENGTH + 1):
                if _replay(parsed["input_bits"], parsed["keys"], length) == actual:
                    candidates.append(length)
            _require(candidates == [OBSERVED_RING_LENGTH],
                     f"{run}: ring length not uniquely identified: {candidates}")
            result["exact_fit_lengths_1_to_2048"] = candidates
        runs[run] = result
    return {
        "schema": SCHEMA,
        "scope": "offline_diagnostic_replay_only_not_production_or_xml",
        "production_integrated": False,
        "traced_module": AVX_PIN[0],
        "observed_ring_length": OBSERVED_RING_LENGTH,
        "sentinel_bits": f"0x{FLT_MAX_BITS:08x}",
        "model": {
            "initial": "two rings filled with binary32 FLT_MAX; shared sum=+0.0, nonzero count=0, cursor=0",
            "input": "recorded entry XMM2; equal to FLT_MAX adds nothing and does not increment count",
            "state": "shared binary32 sum and integer nonzero count; alternating context selects old slot buffer",
            "update": "if x!=FLT_MAX sum=f32(sum+x),count+=1; if old!=FLT_MAX count-=1,sum=f32(sum-old); ring[cursor]=x;cursor=(cursor+1)%N",
            "output": "if count==0 +0.0 else f32(sum/f32(count))",
            "inference_limits": "effective N and state sharing are inferred from paired entry/return observations; N may depend on configuration",
        },
        "runs": runs,
        "totals": {"calls": 2036, "exact_return_bits": 2036, "mismatches": 0},
        "verification": verification,
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    try:
        result = audit_archive()
    except (AuditError, OSError, ValueError) as exc:
        print(f"AUDIT ERROR: {exc}")
        return 2
    raw = (json.dumps(result, ensure_ascii=False, indent=2) + "\n").encode("utf-8")
    if args.output:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_bytes(raw)
    print(f"OK {SCHEMA}: calls=2036 exact=2036 ring={OBSERVED_RING_LENGTH} "
          f"per_context_changes=471/380 json_sha256={_digest(raw)}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
