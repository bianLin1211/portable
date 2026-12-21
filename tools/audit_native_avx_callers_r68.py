#!/usr/bin/env python3
"""Read-only audit of R68 native AVX call sites, arguments, returns and getters.

This is a diagnostic for one archived Windows capture.  It does not execute
the vendor DLLs, write XML, or implement a production upstream algorithm.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import re
import struct
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ARCHIVE = ROOT / "analysis/native_avx_callers_r68"
SCHEMA = "vibra.native-avx-caller-audit-r68/v1"
FLT_MAX_BITS = 0x7F7FFFFF
FLT_MAX = struct.unpack("<f", struct.pack("<I", FLT_MAX_BITS))[0]

RETURN_RVAS = {
    "zero_first": 0x3833AA,
    "zero_second": 0x3833C4,
    "main_first": 0x383497,
    "main_second": 0x3834B1,
    "reject_first": 0x3835B2,
    "reject_second": 0x3835CC,
}
COUNTER_NAMES = {
    "zero_first": "zero_path_first_entries",
    "zero_second": "zero_path_second_entries",
    "main_first": "main_first_entries",
    "main_second": "main_second_entries",
    "reject_first": "rejected_first_entries",
    "reject_second": "rejected_second_entries",
}
CAPTURE_PIN = (2335, "a7e43cb18c533f20903678b7e46c756412b452ef754ec081300d73ec15f2b9b7")
FILE_PINS = {
    "avx_return_trace.tsv": (201621, "3b5b23e6ae115a25ccc1505b43e1bd2b69b78d04d4d35f05be8f53f80d1ecf54"),
    "live.tsv": (2999979, "12a37991d0888cecee58b1ae555719a64f7451f9c109d4ea27926cc163256876"),
    "native_M.xml": (715367, "d458352da35e0e888fb3329b9f387346de31363b0a08e407d0e59143092e2f6b"),
    "native_hist_h_callback_stream.txt": (101180, "879c99ed057fe1e133232c273cae374caefc010e453c002a229ccdb01876c208"),
    "native_var_events.csv": (65995, "7645be866e9ebfae70679ac437785ad43905bd3942337622b8d515deb55c1169"),
    "probe.log": (38359, "7fb1539632294babf80877aa44168bfe52ea94fe59ce0cc9cffc01e3ae20f128"),
    "native_caller_probe.cpp": (22909, "e6f5e74cc84fa6691b547cf19b9acccb80538832b5f28a6bd0a3c4f702fc66c1"),
}
VENDOR_PINS = {
    "run/ViEngine.dll": (5109760, "5b58bde149b27d0d48acae17304d8cd98d67d09cbea929e8b81b6635c3de977f"),
    "run/ViEngineEx.dll": (1686016, "5ed4aec728c0c660eaedd674c235ff34ec1e81192bcb916c752098944deca8ba"),
    "run/ViEngineExAPI.dll": (192512, "c9610dfc99ae6aea15724f54cbf19d82be9ad4c364b449f4ea5dbc23d2f1bba4"),
    "run/ViEngineAVX.dll": (5110784, "29bbebf414c56d54c11b834ad9cee6aef227614476c13feb9fb6cfa060887d5f"),
    "lib/ViEngineExAPI.lib": (15382, "f11d7e60c742a074261a3f9007fddc94a4c45af0659a9d5033e1a8e3a0bb9188"),
    "run/ffmpeg.exe": (68689920, "d31ebba89cb8769ee3b4de88c17d06fef6a00d818ff464e72740d4e7f0584aa7"),
}
STIMULUS_PIN = (
    ROOT / "analysis/native_f6f9_time_windows_r58/stimulus.avi",
    9364974,
    "88d46c015d0049d4b221940ca59a439faeafbed1e72d81b53bfe216d4b2d905f",
)


def _require(condition: bool, message: str) -> None:
    if not condition:
        raise ValueError(message)


def _sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        while chunk := stream.read(1 << 20):
            digest.update(chunk)
    return digest.hexdigest()


def _check_file(path: Path, pin: tuple[int, str]) -> None:
    _require(path.is_file(), f"missing pinned file: {path}")
    _require((path.stat().st_size, _sha256(path)) == pin, f"pin mismatch: {path}")


def verify_pins(archive: Path = ARCHIVE, vendor: Path = ROOT / "Vibraimage_SDK") -> list[str]:
    checked: list[str] = []
    _check_file(archive / "capture.json", CAPTURE_PIN)
    checked.append("capture.json")
    for name, pin in FILE_PINS.items():
        _check_file(archive / name, pin)
        checked.append(name)
    for name, pin in VENDOR_PINS.items():
        _check_file(vendor / name, pin)
        checked.append("vendor/" + name)
    _check_file(STIMULUS_PIN[0], STIMULUS_PIN[1:])
    checked.append("R58 stimulus.avi")
    return checked


def _f32(bits: int) -> float:
    return struct.unpack("<f", struct.pack("<I", bits))[0]


def _bits(value: float) -> int:
    return struct.unpack("<I", struct.pack("<f", value))[0]


def _binary32(value: float) -> float:
    # The C++ implementation rounds through volatile double to a binary32 cast.
    return struct.unpack("<f", struct.pack("<f", value))[0]


def _replay(entry_bits: list[int], keys: list[int], length: int = 100) -> list[int]:
    """Apply the frozen R67 alternating-bank update to observed entry arguments."""
    _require(length > 0 and len(entry_bits) == len(keys), "invalid replay shape")
    banks = [[FLT_MAX] * length, [FLT_MAX] * length]
    running = 0.0
    count = 0
    pointer = 0
    result: list[int] = []
    for raw_bits, key in zip(entry_bits, keys):
        x = _f32(raw_bits)
        if x != FLT_MAX:
            running = _binary32(running + x)
            count += 1
        bank = banks[key]
        old = bank[pointer]
        if old != FLT_MAX:
            count -= 1
            running = _binary32(running - old)
        bank[pointer] = x
        pointer = (pointer + 1) % length
        if count == 0:
            result.append(0)
        else:
            result.append(_bits(_binary32(running / float(count))))
    return result


def _ordered_float(bits: int) -> int:
    return (~bits & 0xFFFFFFFF) if bits >> 31 else bits | 0x80000000


def _audit_trace(text: str, log_text: str) -> dict:
    match = re.search(
        r"entry_trace=base=(\d+) site0=(\d+)/original=([0-9a-f]+) "
        r"site1=(\d+)/original=([0-9a-f]+) site2=(\d+)/original=([0-9a-f]+)",
        log_text,
    )
    _require(match is not None, "entry_trace configuration line missing")
    base = int(match.group(1))
    _require([int(match.group(i)) for i in (2, 4, 6)] == [3684720, 3684793, 3684972],
             "unexpected hook RVAs")
    _require([match.group(i) for i in (3, 5, 7)] == ["00000048", "000000c3", "000000c3"],
             "unexpected original hook bytes")
    lines = text.splitlines()
    expected_header = [
        "sequence", "qpc", "kind", "bits", "f32", "tid", "rcx", "rdx", "r9",
        "selector_at_rdx_20", "caller_return",
    ]
    _require(lines and lines[0].split("\t") == expected_header, "trace header mismatch")
    rows: list[dict] = []
    for number, line in enumerate(lines[1:], 1):
        parts = line.split("\t")
        _require(len(parts) == len(expected_header), f"trace column count line {number}")
        row = dict(zip(expected_header, parts))
        parsed = {
            "sequence": int(row["sequence"]), "qpc": int(row["qpc"]),
            "kind": int(row["kind"]), "bits": int(row["bits"]), "f32": row["f32"],
            "tid": int(row["tid"]), "rcx": int(row["rcx"]), "rdx": int(row["rdx"]),
            "r9": int(row["r9"]), "selector": int(row["selector_at_rdx_20"]),
            "caller_return": int(row["caller_return"]),
        }
        _require(parsed["sequence"] == number - 1, f"non-contiguous trace sequence {number}")
        _require(0 <= parsed["bits"] <= 0xFFFFFFFF, f"bits out of range line {number}")
        _require(_bits(float(parsed["f32"])) == parsed["bits"], f"binary32 text mismatch line {number}")
        parsed["kind"] = parsed.pop("kind")
        rows.append(parsed)
    _require(len(rows) == 2036, "expected 2036 trace records")
    _require(all(b["qpc"] >= a["qpc"] for a, b in zip(rows, rows[1:])), "non-monotonic QPC")
    _require(len({r["tid"] for r in rows}) == 1, "multiple native trace threads")
    entries, returns = rows[::2], rows[1::2]
    _require(all(r["kind"] == 0 for r in entries), "entry record not marked kind 0")
    _require(all(r["kind"] in (1, 2) for r in returns), "unexpected return kind")
    _require(all(r["caller_return"] == 0 for r in returns), "return has nonzero caller slot")
    _require(all(r["bits"] == 0 for r in returns if r["kind"] == 1), "zero return has nonzero bits")
    _require(len(set(r["rcx"] for r in entries)) == 1, "different receiver pointers")
    receiver = entries[0]["rcx"]
    _require(all(r["rdx"] - receiver in (224, 272) for r in entries), "unknown bank pointer")
    # Actual caller slots are return addresses after the linked CALL instruction.
    for r in entries:
        r["rva"] = r["caller_return"] - base
        _require(r["rva"] in RETURN_RVAS.values(), f"unexpected caller RVA {r['rva']:#x}")
    counts = Counter(r["rva"] for r in entries)
    counts_by_name = {name: counts[rva] for name, rva in RETURN_RVAS.items()}
    _require(counts_by_name == {
        "zero_first": 0, "zero_second": 0, "main_first": 230, "main_second": 230,
        "reject_first": 279, "reject_second": 279,
    }, "unexpected observed caller distribution")
    for a, b in zip(entries[::2], entries[1::2]):
        _require(b["sequence"] == a["sequence"] + 2, "entry pair not adjacent")
        _require((a["rva"], b["rva"]) in (
            (RETURN_RVAS["main_first"], RETURN_RVAS["main_second"]),
            (RETURN_RVAS["reject_first"], RETURN_RVAS["reject_second"]),
        ), "unexpected call-site pair")
    main_first = [r for r in entries if r["rva"] == RETURN_RVAS["main_first"]]
    main_second = [r for r in entries if r["rva"] == RETURN_RVAS["main_second"]]
    reject = [r for r in entries if r["rva"] in (RETURN_RVAS["reject_first"], RETURN_RVAS["reject_second"])]
    _require(all(_f32(r["bits"]) == FLT_MAX for r in reject), "rejected call not FLT_MAX")
    _require(all(math.isfinite(_f32(r["bits"])) and _f32(r["bits"]) > 0 for r in main_first + main_second),
             "main-path argument not finite positive")
    _require(len({r["bits"] for r in main_first}) == 227, "main-first distinct count mismatch")
    _require(len({r["bits"] for r in main_second}) == 230, "main-second not all distinct")
    forwarded = sum(returns[i]["bits"] == entries[i + 1]["bits"]
                    for i, r in enumerate(entries[:-1]) if r["rva"] == RETURN_RVAS["main_first"])
    _require(forwarded == 230, "first-bank return not forwarded to second call")
    keys = [0 if r["rdx"] - receiver == 224 else 1 for r in entries]
    _require(Counter(keys) == {0: 509, 1: 509}, "bank selection count mismatch")
    _require(all(a != b for a, b in zip(keys, keys[1:])), "bank selection not alternating")
    predicted = _replay([r["bits"] for r in entries], keys, 100)
    actual_returns = [r["bits"] for r in returns]
    exact = sum(a == b for a, b in zip(predicted, actual_returns))
    _require(exact == len(returns), f"return replay mismatch {exact}/{len(returns)}")
    return {
        "module_base_decimal": base,
        "records": len(rows), "entry_calls": len(entries), "return_events": len(returns),
        "entry_records_kind0": len(entries), "zero_return_records_kind1": sum(r["kind"] == 1 for r in returns),
        "mean_return_records_kind2": sum(r["kind"] == 2 for r in returns),
        "caller_return_rvas_hex": {name: f"{rva:#x}" for name, rva in RETURN_RVAS.items()},
        "caller_counts_observed": counts_by_name,
        "main_pairs": len(main_first), "rejected_sentinel_pairs": len(reject) // 2,
        "first_bank_return_equals_second_bank_entry_bits": forwarded,
        "bank_two_fixed_length_replay_exact": exact,
        "main_first_argument_unique_bits": len({r["bits"] for r in main_first}),
        "main_first_argument_range_f32": [min(_f32(r["bits"]) for r in main_first),
                                             max(_f32(r["bits"]) for r in main_first)],
        "main_second_argument_range_f32": [min(_f32(r["bits"]) for r in main_second),
                                              max(_f32(r["bits"]) for r in main_second)],
        "main_first_argument_bits_hex": [f"{r['bits']:08x}" for r in main_first],
        "main_first_entry_ranks": [r["sequence"] // 2 for r in main_first],
        "first_bank_write_bits_hex": [f"{r['bits']:08x}" for r in entries if r["rdx"] - receiver == 224],
        "first_bank_return_bits_hex": [f"{returns[i]['bits']:08x}"
                                         for i, r in enumerate(entries[:-1])
                                         if r["rva"] == RETURN_RVAS["main_first"]],
    }


def _audit_live(text: str, trace: dict) -> dict:
    lines = text.splitlines()
    expected_header = ["poll", "ms", "id", "sub_id", "bits", "f32", "time", "progress", "nframe", "ready"]
    _require(lines and lines[0].split("\t") == expected_header, "live header mismatch")
    targets = {(191, 0), (192, 0), (193, 0), (194, 0),
               (10009, 191), (10009, 192), (10009, 193), (10009, 194)}
    series: dict[tuple[int, int], list[tuple[int, int]]] = {target: [] for target in targets}
    by_poll: dict[int, set[tuple[int, int]]] = {}
    last_ms = -1
    for number, line in enumerate(lines[1:], 2):
        parts = line.split("\t")
        _require(len(parts) == 10, f"live column count line {number}")
        poll, ms, ident, sub, bits = map(int, parts[:5])
        _require(0 <= bits <= 0xFFFFFFFF, f"live bits out of range line {number}")
        _require(_bits(float(parts[5])) == bits, f"live binary32 mismatch line {number}")
        _require(math.isfinite(float(parts[6])) and float(parts[6]) >= 0, f"bad live time line {number}")
        _require((ident, sub) in targets, f"unexpected live target line {number}")
        _require(ms >= last_ms, "live milliseconds go backward")
        last_ms = ms
        by_poll.setdefault(poll, set()).add((ident, sub))
        series[(ident, sub)].append((ms, bits))
    _require(len(series[(191, 0)]) == 6151 and list(by_poll) == list(range(6151)), "live poll coverage mismatch")
    _require(all(value == targets for value in by_poll.values()), "incomplete live target set")
    changes: dict[str, list[tuple[int, int]]] = {}
    for ident in (191, 192, 193, 194):
        values: list[tuple[int, int]] = []
        for ms, bits in series[(ident, 0)]:
            if not values or values[-1][1] != bits:
                values.append((ms, bits))
        changes[str(ident)] = values
    main_first = [int(x, 16) for x in trace["main_first_argument_bits_hex"]]
    first_return = [int(x, 16) for x in trace["first_bank_return_bits_hex"]]
    getter_input = [bits for _, bits in changes["193"] if bits != 0]
    getter_mean = [bits for _, bits in changes["191"] if bits != 0]
    getter_std = [bits for _, bits in changes["192"]]
    _require(len(getter_input) == len(main_first) == 230, "getter193 argument count mismatch")
    _require(getter_input == main_first, "getter193 not positionwise equal to traced bank entry")
    _require(len(getter_mean) == len(first_return) == 230, "getter191 return count mismatch")
    _require(getter_mean == first_return, "getter191 not positionwise equal to first return")
    # Reconstruct the first bank's population sigma with the documented canonical
    # binary64 estimator. This is an approximation to native rounding, not an
    # assertion about the vendor's accumulation order.
    bank = [FLT_MAX] * 100
    canonical: list[int] = []
    # Bank zero is written on its 509 selected entries, including rejected
    # FLT_MAX insertions, at the shared cursor positions 0,2,4,... modulo 100.
    for written, raw_hex in enumerate(trace["first_bank_write_bits_hex"]):
        raw = int(raw_hex, 16)
        bank[(2 * written) % 100] = _f32(raw)
        if raw == FLT_MAX_BITS:
            continue
        nonzero = [x for x in bank if x != FLT_MAX]
        mean = math.fsum(nonzero) / len(nonzero)
        sigma = math.sqrt(math.fsum((x - mean) ** 2 for x in nonzero) / len(nonzero))
        canonical.append(_bits(sigma))
    _require(len(getter_std) == len(canonical) == 230, "getter192 population sigma count mismatch")
    pairs = []
    for index, (observed, expected) in enumerate(zip(getter_std, canonical)):
        distance = _ordered_float(observed) - _ordered_float(expected)
        _require(abs(distance) <= 2, f"getter192 outside two ULP at main call {index}")
        pairs.append({"call": index, "observed_bits": f"{observed:08x}",
                      "canonical_population_sigma_bits": f"{expected:08x}", "ulp_delta": distance})
    exact = sum(pair["ulp_delta"] == 0 for pair in pairs)
    observations = {}
    for ident in (191, 192, 193, 194):
        values = changes[str(ident)]
        observations[str(ident)] = {
            "change_runs_including_initial_zero": len(values),
            "nonzero_changes": sum(bits != 0 for _, bits in values),
            "first_nonzero_ms": next(ms for ms, bits in values if bits),
            "last_change_ms": values[-1][0],
            "last_bits_hex": f"{values[-1][1]:08x}",
            "last_f32": _f32(values[-1][1]),
        }
    return {
        "rows": len(lines) - 1, "polls": len(by_poll), "targets_per_poll": len(targets),
        "direct_getter_observations": observations,
        "relations": {
            "direct193_equals_main_first_entry_positionwise_bits": 230,
            "direct191_equals_first_bank_return_positionwise_bits": 230,
            "direct191_equals_forwarded_second_entry_positionwise_bits": 230,
            "direct192_population_sigma_calls_checked": 230,
            "direct192_canonical_bits_exact": exact,
            "direct192_canonical_abs_ulp_le_2": len(pairs),
            "direct192_canonical_max_abs_ulp": max(abs(pair["ulp_delta"]) for pair in pairs),
            "direct194_simple_entry_or_return_equality_claimed": False,
        },
        "direct192_population_sigma_comparison": pairs,
        "change_run_bits_hex": {key: [f"{bits:08x}" for _, bits in values] for key, values in changes.items()},
    }


def evaluate(root: Path = ROOT, archive: Path = ARCHIVE, *, check_pins: bool = True) -> dict:
    pins_checked = verify_pins(archive, root / "Vibraimage_SDK") if check_pins else []
    trace = _audit_trace((archive / "avx_return_trace.tsv").read_text(encoding="utf-8"),
                         (archive / "probe.log").read_text(encoding="utf-8"))
    live = _audit_live((archive / "live.tsv").read_text(encoding="utf-8"), trace)
    return {
        "schema": SCHEMA,
        "scope": "one native Windows capture; read-only caller/argument/getter relations, not a production upstream",
        "pins_checked": pins_checked,
        "trace": trace,
        "live": live,
        "limits": [
            "GetVarF1 was polled; these are observed getter changes, not a per-frame vendor event bus.",
            "The zero-argument paths at 0x3833a6/0x3833c0 were not entered in this capture.",
            "Getter 194 is retained as observed only; a simple entry/return/statistic formula was not established.",
            "Getter 192 agrees with the bank population sigma estimator to at most two binary32 ULPs; vendor accumulation order is not recovered.",
            "The production image-to-period upstream, raw F9 upstream, histH buckets and XML emission are not implemented here.",
            "Windows-only bounded diagnostic; original vendor files were not changed, and Linux was not tested.",
        ],
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    try:
        report = evaluate()
        encoded = (json.dumps(report, ensure_ascii=False, indent=2) + "\n").encode("utf-8")
        if args.output:
            args.output.write_bytes(encoded)
        digest = hashlib.sha256(encoded).hexdigest()
        t, l = report["trace"], report["live"]
        print(f"OK {SCHEMA}: calls={t['entry_calls']} replay={t['bank_two_fixed_length_replay_exact']}/{t['entry_calls']} "
              f"forwarded={t['first_bank_return_equals_second_bank_entry_bits']}/230 "
              f"direct191={l['relations']['direct191_equals_first_bank_return_positionwise_bits']}/230 "
              f"direct193={l['relations']['direct193_equals_main_first_entry_positionwise_bits']}/230 "
              f"direct192_exact={l['relations']['direct192_canonical_bits_exact']}/230 "
              f"max_ulp={l['relations']['direct192_canonical_max_abs_ulp']} json_sha256={digest}")
    except (ValueError, OSError, KeyError) as exc:
        print(f"FAIL: {exc}")
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
