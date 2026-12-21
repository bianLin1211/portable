#!/usr/bin/env python3
"""Read-only, bounded ProcDT evidence audit (Round 62).

This does not call the SDK or reproduce ProcDT.  It tests a small candidate
accumulator against already captured GetVarF1 readings and reports its first
divergence.  The first divergence is part of the result, not an error to hide.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
R61 = "analysis/native_grouped_scalars_r61/native_values_group.tsv"
R54A = "analysis/native_f6f9_aggregation_r54/run_a_values.tsv"
R54B = "analysis/native_f6f9_aggregation_r54/run_b_values.tsv"
PINS = {
    R61: (17162914, "02f279c92bbd006de0dd3a57efd4e6d53823a6d387f9b7a38d4f5f74b3caf73f"),
    R54A: (2920619, "5cffff7801043096bbb9dc5997b8dd70385223ae267c2fc1b110838689892d18"),
    R54B: (2915535, "80269b1c18979cb0a1e3ff197dcc030ba250c382043359e989733e5d5b7ad2c3"),
    "unified/procdt_add.c": (3292, "1cb477a8afc0f66b1e9c6296372cfe2ec4cb6a34e046998d2598856a53eb626b"),
    "unified/procdt_methods.c": (20315, "fa0d7a5b756cec6e4970aacc65bb66a7c5ef2d9bf527696b9d0f806887da1318"),
}
SCHEMA = "vibra.native-procdt-raw-bounded-audit-r62/v1"


def _hash(path: Path) -> tuple[int, str]:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            digest.update(block)
    return path.stat().st_size, digest.hexdigest()


def _f32(value: float) -> float:
    return struct.unpack("<f", struct.pack("<f", value))[0]


def _bits(value: float) -> str:
    return f"{struct.unpack('<I', struct.pack('<f', value))[0]:08x}"


def _value(word: str) -> float:
    return struct.unpack("<f", struct.pack("<I", int(word, 16)))[0]


def read_direct(root: Path, relative: str) -> dict[int, list[str]]:
    """Return each direct scalar's sampled nonzero change sequence, as hex bits."""
    result = {ident: [] for ident in (191, 192, 193, 194)}
    last: dict[int, str] = {}
    with (root / relative).open(encoding="utf-8", newline="") as stream:
        header = stream.readline().rstrip("\r\n").split("\t")
        ci = {name: index for index, name in enumerate(header)}
        required = {"id", "sub_id", "bits"}
        if not required <= ci.keys():
            raise ValueError(f"missing direct columns in {relative}")
        for line_no, line in enumerate(stream, 2):
            fields = line.rstrip("\r\n").split("\t")
            ident = int(fields[ci["id"]])
            if ident not in result or int(fields[ci["sub_id"]]) != 0:
                continue
            word = f"{int(fields[ci['bits']]):08x}"
            if not math.isfinite(_value(word)):
                raise ValueError(f"unexpected nonfinite direct sample at {relative}:{line_no}")
            if last.get(ident) != word:
                last[ident] = word
                if word != "00000000":
                    result[ident].append(word)
    return result


def std_population(buffer: list[float], sentinel: float) -> float:
    """Float32 ascending sum / square sum, as suggested by FUN_1803837c0."""
    total = _f32(0.0)
    count = 0
    for value in buffer:
        if value != sentinel:
            total = _f32(total + value)
            count += 1
    if not count:
        return 0.0
    mean = _f32(total / _f32(float(count)))
    squares = _f32(0.0)
    for value in buffer:
        if value != sentinel:
            delta = _f32(mean - value)
            squares = _f32(squares + _f32(delta * delta))
    return _f32(math.sqrt(_f32(squares / _f32(float(count)))))


def candidate_prefix(period_words: list[str]) -> dict[int, list[str]]:
    """Candidate two-buffer insert before overwrite.

    Capacity 50 is a diagnostic non-wrapping premise, NOT a recovered setting.
    The two calls use alternating indices in a shared next-index and shared
    float32 sum/count.  F6 is the first call's return; F7/F9 read their
    respective buffers after both calls.  No algorithm beyond this prefix is
    claimed.
    """
    capacity = 50
    sentinel = _value("7f7fffff")
    primary = [sentinel] * capacity
    secondary = [sentinel] * capacity
    next_index = valid = 0
    total = _f32(0.0)
    out = {191: [], 192: [], 194: []}
    for word in period_words:
        period = _value(word)
        # First native-style insertion: the period into the primary buffer.
        valid += 1
        total = _f32(period + total)
        old = primary[next_index]
        if old != sentinel:
            valid -= 1
            total = _f32(total - old)
        primary[next_index] = period
        next_index = (next_index + 1) % capacity
        f6 = _f32(total / _f32(float(valid))) if valid else 0.0
        # Second insertion: the first return into the secondary buffer.
        valid += 1
        total = _f32(f6 + total)
        old = secondary[next_index]
        if old != sentinel:
            valid -= 1
            total = _f32(total - old)
        secondary[next_index] = f6
        next_index = (next_index + 1) % capacity
        out[191].append(_bits(f6))
        out[192].append(_bits(std_population(primary, sentinel)))
        scaled = _f32(std_population(secondary, sentinel) * _f32(10.0))
        out[194].append(_bits(scaled if scaled <= _f32(1.0) else _f32(1.0)))
    return out


def _prefix_report(observed: list[str], predicted: list[str]) -> dict:
    exact = []
    for index, (want, got) in enumerate(zip(observed, predicted), 1):
        if want != got:
            break
        exact.append(index)
    mismatch = len(exact) + 1
    return {
        "exact_prefix_length": len(exact),
        "first_mismatch_index": mismatch if mismatch <= min(len(observed), len(predicted)) else None,
        "observed_at_mismatch": observed[mismatch - 1] if mismatch <= len(observed) else None,
        "predicted_at_mismatch": predicted[mismatch - 1] if mismatch <= len(predicted) else None,
        "observed_count": len(observed),
        "not_equal_after_prefix_is_retained": True,
    }


def audit(root: Path = ROOT, check_pins: bool = True) -> dict:
    verified = {}
    for relative, (size, digest) in PINS.items():
        path = root / relative
        if not path.is_file():
            raise ValueError(f"missing evidence: {relative}")
        actual_size, actual_digest = _hash(path)
        if check_pins and (actual_size, actual_digest) != (size, digest):
            raise ValueError(f"evidence fingerprint mismatch: {relative}")
        verified[relative] = {"bytes": actual_size, "sha256": actual_digest}
    observed = {name: read_direct(root, name) for name in (R61, R54A, R54B)}
    base = observed[R61]
    cross_run = {name: observed[name] == base for name in (R54A, R54B)}
    periods = [_bits(_value(word)) for word in base[193]]
    # _bits(_value(word)) canonicalizes the retained bit word.
    predicted = candidate_prefix(periods)
    f6 = _prefix_report(base[191], predicted[191])
    f7 = _prefix_report(base[192], predicted[192][1:])
    f9 = _prefix_report(base[194], predicted[194][1:])
    # The only discrepancy in the exact-prefix plus next native F7 sample is 1 ULP.
    f7_next_ulp = abs(int(base[192][f7["exact_prefix_length"]], 16) -
                      int(predicted[192][1:][f7["exact_prefix_length"]], 16)) == 1
    ok = (all(cross_run.values()) and
          [len(base[i]) for i in (191, 192, 193, 194)] == [110, 109, 110, 109] and
          f6["exact_prefix_length"] == 11 and
          f7["exact_prefix_length"] == 9 and f7_next_ulp and
          f9["exact_prefix_length"] == 10)
    if not ok:
        raise ValueError("bounded candidate no longer matches the frozen observations")
    return {
        "schema": SCHEMA,
        "scope": "bounded_diagnostic_only_not_production_or_full_procdt",
        "verified_inputs": verified,
        "nonzero_change_counts": {str(k): len(v) for k, v in base.items()},
        "r54_runs_equal_r61_direct_change_sequences": cross_run,
        "candidate": {
            "diagnostic_capacity_not_native_setting": 50,
            "inserted_period_source": "observed direct 193 values, not predicted upstream",
            "shared_next_index_advances_once_per_insertion": True,
            "roles_tested": {
                "191": "first insertion return, float32 shared sum / valid count",
                "192": "primary-buffer population standard deviation",
                "193": "input last crossing period, not predicted by this candidate",
                "194": "min(1, float32(primary-free secondary population std * 10))",
            },
        },
        "comparisons": {
            "191": f6, "192": f7, "194": f9,
            "192_next_sample_is_one_ulp_away": f7_next_ulp,
        },
        "first_twelve_observed_191": [
            {"word": word, "f32": _value(word)} for word in base[191][:12]
        ],
        "limitations": [
            "Only the initial prefix is reproduced; mismatch at the next samples is explicit.",
            "Capacity 50 is a premise avoiding wrap, not evidence of the native ring length.",
            "The period sequence is observed native output, not an independent upstream computation.",
            "No full ProcDT output, image-to-F6/F9 path, histogram production, or XML acceptance is claimed.",
        ],
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    try:
        report = audit()
    except (OSError, ValueError) as error:
        print(f"ERROR {error}")
        return 1
    raw = (json.dumps(report, ensure_ascii=False, indent=2) + "\n").encode("utf-8")
    if args.output:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_bytes(raw)
    c = report["comparisons"]
    print(f"OK {SCHEMA}: F6={c['191']['exact_prefix_length']}/110 F7={c['192']['exact_prefix_length']}/109 "
          f"F7_next_1ulp={c['192_next_sample_is_one_ulp_away']} F9={c['194']['exact_prefix_length']}/109 "
          f"json_sha256={hashlib.sha256(raw).hexdigest()}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
