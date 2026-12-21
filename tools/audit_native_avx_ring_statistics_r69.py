#!/usr/bin/env python3
"""Read-only audit of the R69 native AVX ring-statistics reconstruction.

The frozen R68 trace supplies entry arguments and observed returns.  This
module reads the pinned vendor DLL as data to check a few machine-code and
constant signatures, then replays the inferred binary32 algorithm in Python.
It never loads the DLL, emits XML, or changes the production detector.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import struct
from pathlib import Path

import audit_native_avx_callers_r68 as r68

ROOT = Path(__file__).resolve().parents[2]
ARCHIVE = ROOT / "analysis/native_avx_callers_r68"
SCHEMA = "vibra.native-avx-ring-statistics-r69/v1"
R68_TOOL_PIN = (20100, "b80627b21b0979490ba08154acfb1c4256f08f254e9ef611a9ac8c5c51dfdfab")
FLT_MAX_BITS = r68.FLT_MAX_BITS
FLT_MAX = r68.FLT_MAX
RING_LENGTH = 100
SELECTED_LOGICAL_ROTATION = 8

# Each entry is an RVA and the exact file bytes beginning there.  RVAs in the
# comments are relative to the DLL image base (0x180000000 in the static dump).
SIGNATURES = {
    "statistics_prologue": (0x383760, "48895c240857448b592833db8bd3448bcbc5fa101dfbcb11"),
    "statistics_skip_flt_max_then_add": (0x3837bf, "c5fa58c1ffc2c5fa1049"),
    "statistics_divide_sum_by_count": (0x38385a, "c5fa5ee54183fb04"),
    "statistics_centered_square_accumulate": (0x38389d, "c5da5cc0c5fa59c8c5ea58d1"),
    "statistics_divide_squares_by_count": (0x383902, "c5ea5ec5488b5c24"),
    "statistics_zero_return_path": (0x383954, "488b5c2410c5f828c25fc3"),
    "statistics_return": (0x38395e, "c3"),
    "mean_prologue": (0x383970, "4883ec28488b81300c00004c63511c4d"),
    "mean_add_count_and_store_running": (0x3839d2, "c4c162588408d400000041ff8408dc000000c4c17a118408d400"),
    "mean_subtract_running_and_store": (0x383a0e, "c5fa5cc9c4c17a118c08d400"),
    "mean_write_new_input": (0x383a1c, "c4c17a111c81418b"),
    "sqrtf_import_jump": (0x399418, "ff252a740000"),
}

CONSTANTS = {
    "positive_flt_max": (0x4A0374, 4, "ffff7f7f"),
    "float_one": (0x3A2250, 4, "0000803f"),
    "double_one": (0x3A2D18, 8, "000000000000f03f"),
    "float_ten": (0x4A535C, 4, "00002041"),
}


def _require(condition: bool, message: str) -> None:
    if not condition:
        raise ValueError(message)


def _check_file(path: Path, pin: tuple[int, str]) -> None:
    r68._check_file(path, pin)


def verify_pins(archive: Path = ARCHIVE, vendor: Path = ROOT / "Vibraimage_SDK",
                r68_tool: Path = Path(__file__).with_name("audit_native_avx_callers_r68.py")) -> list[str]:
    checked = r68.verify_pins(archive, vendor)
    _check_file(r68_tool, R68_TOOL_PIN)
    checked.append("R68 audit tool")
    return checked


def _rva_bytes(data: bytes, rva: int, size: int) -> bytes:
    """Read a raw PE image by RVA using its section directory."""
    _require(size > 0 and 0 <= rva < 0x100000000, "invalid RVA request")
    _require(len(data) >= 0x40 and data[:2] == b"MZ", "not a PE image")
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    _require(pe + 24 <= len(data) and data[pe:pe + 4] == b"PE\0\0", "bad PE header")
    sections = struct.unpack_from("<H", data, pe + 6)[0]
    optional_size = struct.unpack_from("<H", data, pe + 20)[0]
    table = pe + 24 + optional_size
    _require(table + 40 * sections <= len(data), "truncated PE section table")
    _require(0 < sections <= 96, "unexpected section count")
    for index in range(sections):
        offset = table + 40 * index
        virtual_size, virtual_rva, raw_size, raw_pointer = struct.unpack_from("<IIII", data, offset + 8)
        if virtual_rva <= rva and rva + size <= virtual_rva + virtual_size:
            raw_offset = raw_pointer + rva - virtual_rva
            _require(0 <= raw_offset and raw_offset + size <= raw_pointer + raw_size <= len(data),
                     "RVA range outside raw section data")
            return data[raw_offset:raw_offset + size]
    raise ValueError(f"RVA not mapped: {rva:#x} + {size}")


def _decode_constant(kind: str, raw: bytes) -> float:
    if kind == "double_one":
        return struct.unpack("<d", raw)[0]
    return struct.unpack("<f", raw)[0]


def _inspect_static(data: bytes) -> dict:
    """Check the byte-level premises of the inferred native operations."""
    signatures = []
    for name, (rva, expected) in SIGNATURES.items():
        actual = _rva_bytes(data, rva, len(expected) // 2)
        _require(actual.hex() == expected, f"vendor machine signature changed: {name}")
        signatures.append({"name": name, "rva": f"{rva:#x}", "bytes_hex": expected})
    constants = {}
    for name, (rva, size, expected) in CONSTANTS.items():
        actual = _rva_bytes(data, rva, size)
        _require(actual.hex() == expected, f"vendor constant changed: {name}")
        value = _decode_constant(name, actual)
        constants[name] = {"rva": f"{rva:#x}", "bytes_hex": expected, "value": value}
    iat_pointer = struct.unpack("<Q", _rva_bytes(data, 0x3A0848, 8))[0]
    import_entry = _rva_bytes(data, iat_pointer, 8)
    _require(import_entry == b"\x17\x01sqrtf\x00", "sqrtf import entry changed")
    return {
        "vendor_sha256_verified_by_pin": hashlib.sha256(data).hexdigest(),
        "signatures": signatures,
        "constants": constants,
        "sqrtf_import": {
            "jump_rva": "0x399418", "iat_slot_rva": "0x3a0848",
            "resolved_hint_name_rva": f"{iat_pointer:#x}",
            "bytes_hex": import_entry.hex(), "name": "sqrtf",
        },
    }


def _replay_snapshots(entry_bits: list[int], keys: list[int]) -> tuple[list[int], list[tuple[tuple[float, ...], tuple[float, ...]]]]:
    """Replay mean updates in logical ring order and snapshot each publication.

    The logical index of the first observed write is zero.  Ring labels are
    arbitrary for the scalar mean; the physical buffer traversal is tested
    separately by rotating these snapshots.
    """
    _require(len(entry_bits) == len(keys) and entry_bits, "invalid ring replay shape")
    banks = [[FLT_MAX] * RING_LENGTH, [FLT_MAX] * RING_LENGTH]
    running = 0.0
    count = 0
    pointer = 0
    result: list[int] = []
    snapshots = []
    for raw_bits, key in zip(entry_bits, keys):
        _require(0 <= raw_bits <= 0xFFFFFFFF and key in (0, 1), "invalid ring input")
        x = r68._f32(raw_bits)
        if x != FLT_MAX:
            running = r68._binary32(running + x)
            count += 1
        old = banks[key][pointer]
        if old != FLT_MAX:
            count -= 1
            running = r68._binary32(running - old)
        banks[key][pointer] = x
        pointer = (pointer + 1) % RING_LENGTH
        value = 0 if count == 0 else r68._bits(r68._binary32(running / float(count)))
        result.append(value)
        if key == 1 and x != FLT_MAX:
            snapshots.append((tuple(banks[0]), tuple(banks[1])))
    return result, snapshots


def _population_sigma_bits(slots: tuple[float, ...]) -> int:
    """Ascending physical-slot pass: binary32 sum, mean, squares, sqrtf."""
    _require(len(slots) == RING_LENGTH, "statistics ring length differs from 100")
    total = r68._binary32(0.0)
    valid = 0
    for value in slots:
        if value != FLT_MAX:
            total = r68._binary32(total + value)
            valid += 1
    if valid == 0:
        return 0
    mean = r68._binary32(total / float(valid))
    squares = r68._binary32(0.0)
    for value in slots:
        if value != FLT_MAX:
            difference = r68._binary32(mean - value)
            squares = r68._binary32(squares + r68._binary32(difference * difference))
    variance = r68._binary32(squares / float(valid))
    return r68._bits(r68._binary32(math.sqrt(variance)))


def _scaled_clamped_bits(sigma_bits: int) -> int:
    scaled = r68._binary32(r68._binary32(10.0) * r68._f32(sigma_bits))
    return r68._bits(r68._binary32(min(r68._binary32(1.0), scaled)))


def _predict_getters(snapshots: list[tuple[tuple[float, ...], tuple[float, ...]]], rotation: int) -> dict[str, list[int]]:
    _require(0 <= rotation < RING_LENGTH, "rotation outside ring")
    out = {str(key): [] for key in (191, 192, 193, 194)}
    for bank_0, bank_1 in snapshots:
        ordered_0 = tuple(bank_0[(rotation + index) % RING_LENGTH] for index in range(RING_LENGTH))
        ordered_1 = tuple(bank_1[(rotation + index) % RING_LENGTH] for index in range(RING_LENGTH))
        sigma_0 = _population_sigma_bits(ordered_0)
        sigma_1 = _population_sigma_bits(ordered_1)
        out["192"].append(sigma_0)
        out["194"].append(_scaled_clamped_bits(sigma_1))
    return out


def _poll_changes(initial_zero: int, accepted_values: list[int]) -> list[int]:
    """Model held-getter runs: collapse adjacent equal binary32 bit patterns."""
    values = [initial_zero]
    for bits in accepted_values:
        if bits != values[-1]:
            values.append(bits)
    return values


def _compare_runs(observed_hex: list[str], predicted: list[int]) -> dict:
    observed = [int(value, 16) for value in observed_hex]
    exact = sum(a == b for a, b in zip(observed, predicted))
    _require(len(observed) == len(predicted), "poll change-run lengths differ")
    return {
        "observed_runs": len(observed), "predicted_runs": len(predicted),
        "positionwise_exact": exact, "all_exact": exact == len(observed),
        "first_observed_bits": observed_hex[0], "first_predicted_bits": f"{predicted[0]:08x}",
        "last_observed_bits": observed_hex[-1], "last_predicted_bits": f"{predicted[-1]:08x}",
        "nonzero_runs": sum(bits != 0 for bits in predicted),
    }


def evaluate(root: Path = ROOT, archive: Path = ARCHIVE, *, check_pins: bool = True) -> dict:
    vendor_path = root / "Vibraimage_SDK/run/ViEngineAVX.dll"
    pins = verify_pins(archive, root / "Vibraimage_SDK") if check_pins else []
    static = _inspect_static(vendor_path.read_bytes())
    trace_text = (archive / "avx_return_trace.tsv").read_text(encoding="utf-8")
    log_text = (archive / "probe.log").read_text(encoding="utf-8")
    trace = r68._audit_trace(trace_text, log_text)
    live = r68._audit_live((archive / "live.tsv").read_text(encoding="utf-8"), trace)
    rows = [line.split("\t") for line in trace_text.splitlines()[1:]]
    entries = rows[::2]
    returns = rows[1::2]
    receiver = int(entries[0][6])
    entry_bits = [int(row[3]) for row in entries]
    keys = [0 if int(row[7]) - receiver == 224 else 1 for row in entries]
    actual_returns = [int(row[3]) for row in returns]
    predicted_returns, snapshots = _replay_snapshots(entry_bits, keys)
    return_exact = sum(a == b for a, b in zip(predicted_returns, actual_returns))
    _require(return_exact == len(actual_returns) == trace["entry_calls"], "mean replay no longer exact")
    _require(len(snapshots) == trace["main_pairs"] == 230, "publication snapshot count mismatch")

    # Trace order: for each accepted pair, key 0 is the first slot and key 1 is
    # the second slot.  The first slot's return is forwarded as the second input.
    accepted_indexes = [index for index in range(1, len(entry_bits)) if keys[index] == 1 and entry_bits[index] != FLT_MAX_BITS]
    direct = _predict_getters(snapshots, SELECTED_LOGICAL_ROTATION)
    direct["191"] = [predicted_returns[index - 1] for index in accepted_indexes]
    direct["193"] = [entry_bits[index - 1] for index in accepted_indexes]
    comparison = {}
    for ident in (191, 192, 193, 194):
        observed = live["change_run_bits_hex"][str(ident)]
        predicted_runs = _poll_changes(0, direct[str(ident)])
        comparison[str(ident)] = _compare_runs(observed, predicted_runs)
        _require(comparison[str(ident)]["all_exact"], f"direct getter {ident} no longer exact")
        comparison[str(ident)]["accepted_values"] = len(direct[str(ident)])
        comparison[str(ident)]["first_accepted_bits"] = f"{direct[str(ident)][0]:08x}"
        comparison[str(ident)]["last_accepted_bits"] = f"{direct[str(ident)][-1]:08x}"

    ranking_192 = []
    ranking_194 = []
    for rotation in range(RING_LENGTH):
        candidate = _predict_getters(snapshots, rotation)
        check_192 = _compare_runs(live["change_run_bits_hex"]["192"], _poll_changes(0, candidate["192"]))
        check_194 = _compare_runs(live["change_run_bits_hex"]["194"], _poll_changes(0, candidate["194"]))
        ranking_192.append([check_192["positionwise_exact"], rotation])
        ranking_194.append([check_194["positionwise_exact"], rotation])
    ranking_192.sort(key=lambda item: (-item[0], item[1]))
    ranking_194.sort(key=lambda item: (-item[0], item[1]))
    both_exact = [item[1] for item in ranking_192 if item[0] == 230
                  and next(other[0] for other in ranking_194 if other[1] == item[1]) == 230]
    _require(both_exact == [SELECTED_LOGICAL_ROTATION], "logical rotation no longer uniquely exact")
    return {
        "schema": SCHEMA,
        "scope": "one frozen Windows capture; static signatures plus independent binary32 replay, not a production integration",
        "pins_checked": pins,
        "static": static,
        "ring_model": {
            "length": RING_LENGTH,
            "logical_initial_cursor_for_replay": 0,
            "selected_ascending_physical_traversal_logical_rotation": SELECTED_LOGICAL_ROTATION,
            "inferred_physical_initial_cursor_if_logical_zero_maps_to_first_write": (-SELECTED_LOGICAL_ROTATION) % RING_LENGTH,
            "mean_returns_exact": return_exact,
            "entry_calls_replayed": len(entry_bits),
            "main_publications": len(snapshots),
            "rejected_sentinel_pairs": trace["rejected_sentinel_pairs"],
            "operation_order": "binary32 running sum/subtract; divide by float(count); ascending physical binary32 sum, mean, centered squared sum, variance; sqrtf; scaled bank one passed through binary32 multiply-by-10 and min-with-1",
        },
        "direct_getter_change_runs": comparison,
        "rotation_scan": {
            "rotations_tested": RING_LENGTH,
            "both_192_and_194_exact_rotations": both_exact,
            "best_192_exact_count_then_rotation": ranking_192[:5],
            "best_194_exact_count_then_rotation": ranking_194[:5],
        },
        "limits": [
            "Empirical reconstruction for the pinned vendor build and this capture; getter polling is not a per-frame event bus.",
            "Static signatures and disassembly identify one binary implementation; no vendor code is loaded by this audit.",
            "Python binary32 operations emulate observed machine rounding; sqrt uses correctly rounded double math.sqrt then binary32 narrowing.",
            "The image-to-period upstream, raw F6/F9 pixel-level production chain, histH buckets, XML writers and HTTP integration remain incomplete.",
            "Windows-only bounded diagnostic; Linux was not tested and original vendor files were not modified.",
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
        ring = report["ring_model"]
        direct = report["direct_getter_change_runs"]
        print(f"OK {SCHEMA}: calls={ring['entry_calls_replayed']} mean={ring['mean_returns_exact']}/{ring['entry_calls_replayed']} "
              f"rotation={ring['selected_ascending_physical_traversal_logical_rotation']} "
              f"direct192={direct['192']['positionwise_exact']}/{direct['192']['observed_runs']} "
              f"direct194={direct['194']['positionwise_exact']}/{direct['194']['observed_runs']} "
              f"direct191={direct['191']['positionwise_exact']}/{direct['191']['observed_runs']} "
              f"direct193={direct['193']['positionwise_exact']}/{direct['193']['observed_runs']} json_sha256={digest}")
    except (ValueError, OSError, KeyError) as exc:
        print(f"FAIL: {exc}")
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
