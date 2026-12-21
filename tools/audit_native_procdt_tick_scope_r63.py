#!/usr/bin/env python3
"""Round 63: check an omitted native branch in the Round 62 bounded model.

No SDK calls.  This verifies pinned disassembly, demonstrates the effect of a
failed insertion, and records a limited negative one-gap search.  It is not an
algorithm recovery or a production integration.
"""
from __future__ import annotations
import argparse
import hashlib
import json
import math
import struct
from pathlib import Path
from audit_native_procdt_raw_r62 import ROOT, R61, PINS as R62_PINS, read_direct, _bits, _value

SCHEMA = "vibra.native-procdt-tick-scope-r63/v1"
METHODS = "unified/procdt_methods.c"


def _f32(x: float) -> float:
    return struct.unpack("<f", struct.pack("<f", x))[0]


def _bits_of(x: float) -> int:
    return struct.unpack("<I", struct.pack("<f", x))[0]


def audit() -> dict:
    path = ROOT / METHODS
    raw = path.read_bytes()
    if (len(raw), hashlib.sha256(raw).hexdigest()) != R62_PINS[METHODS]:
        raise ValueError("pinned decompilation changed")
    lines = raw.decode("utf-8").splitlines()
    expected = {
        95: "FUN_1803839d0(param_1,lVar5 + 0xe0,DAT_1804a0344,param_3);",
        96: "FUN_1803839d0(param_1,lVar5 + 0x110,uVar6,param_3);",
        111: "FUN_1803839d0(param_1,lVar5 + 0xe0,DAT_1804a0344,param_3);",
        112: "FUN_1803839d0(param_1,lVar5 + 0x110,uVar6,param_3);",
        118: "uVar9 = FUN_1803839d0(param_1,lVar5 + 0xe0,fVar12,param_3);",
        119: "FUN_1803839d0(param_1,lVar5 + 0x110,uVar9,param_3);",
        372: "*(float *)(lVar8 + 0xd4 + param_1) = param_3 + *(float *)(lVar8 + 0xd4 + param_1);",
        377: "*piVar1 = *piVar1 + -1;",
        380: "*(float *)(lVar5 + lVar7 * 4) = param_3;",
        382: "*piVar1 = *piVar1 + 1;",
        384: "*(uint *)(lVar8 + 0xd0 + param_1) = (*(int *)(lVar8 + 0xd0 + param_1) + 1U) % uVar3;",
    }
    for line_no, wanted in expected.items():
        if wanted not in lines[line_no - 1]:
            raise ValueError(f"source expectation differs at line {line_no}")

    raw_direct = read_direct(ROOT, R61)
    periods = [_value(w) for w in raw_direct[193]]
    observed = [_value(w) for w in raw_direct[191]]
    sentinel = _value("7f7fffff")

    def insert(state, buffer, value):
        nxt, total, count = state
        old = buffer[nxt]
        if value != sentinel:
            count += 1
            total = _f32(total + value)
        if old != sentinel:
            count -= 1
            total = _f32(total - old)
        buffer[nxt] = value
        return (_f32(total / _f32(float(count))) if count else 0.0,
                ((nxt + 1) % len(buffer), total, count))

    def tick(a, b, state, value=None):
        if value is None:
            _, state = insert(state, a, sentinel)
            _, state = insert(state, b, sentinel)
        else:
            f6, state = insert(state, a, value)
            _, state = insert(state, b, f6)
        return state

    # A deliberately small demonstrator, not a proposed native ring length.
    a, b, state = [sentinel] * 4, [sentinel] * 4, (0, _f32(0), 0)
    f6_plain, state1 = insert(state, a, periods[0])
    _, state1 = insert(state1, b, f6_plain)
    f6_plain2, _ = insert(state1, a, periods[1])
    # Insert one failed tick before the next published period instead.
    a2, b2, state2 = [sentinel] * 4, [sentinel] * 4, (0, _f32(0), 0)
    state2 = tick(a2, b2, state2, periods[0])
    state2 = tick(a2, b2, state2)  # sibling branches at source lines 95-96 or 111-112
    f6_hidden, _ = insert(state2, a2, periods[1])
    demonstration = {
        "diagnostic_capacity_not_native": 4,
        "next_index_without_hidden_tick": state1[0],
        "next_index_with_one_hidden_tick": state2[0],
        "second_published_f6_without_hidden_tick": _bits(f6_plain2),
        "second_published_f6_with_one_hidden_tick": _bits(f6_hidden),
    }
    if demonstration["next_index_without_hidden_tick"] == demonstration["next_index_with_one_hidden_tick"]:
        raise ValueError("demonstrator did not move next index")

    # Limited search: no earlier hidden ticks; one gap immediately before the
    # 12th published crossing.  h0 leaves room for 22 writes without wrap.
    # This is a negative bounded experiment, not a proof about all tick traces.
    p_values = [x for x in periods if x != 0.0]
    y_words = [_bits_of(x) for x in observed if x != 0.0]
    tested = hits = 0
    for capacity in range(23, 129):
        for phase in range(capacity - 22):
            a, b, state = [sentinel] * capacity, [sentinel] * capacity, (phase, _f32(0), 0)
            for k in range(11):
                state = tick(a, b, state, p_values[k])
            for m in range(2 * capacity + 1):
                a2, b2, st = a.copy(), b.copy(), state
                f6, st = insert(st, a2, p_values[11])
                _, st = insert(st, b2, f6)
                if _bits_of(f6) == y_words[11]:
                    hits += 1
                state = tick(a, b, state)  # hidden failed tick for the next m
            tested += 1
    if hits != 0:
        raise ValueError("limited single-gap hypothesis unexpectedly hit; investigate")
    return {
        "schema": SCHEMA,
        "scope": "static_branch_scope_and_limited_diagnostic_only",
        "source_evidence": {
            "file": METHODS, "sha256": hashlib.sha256(raw).hexdigest(),
            "verified_lines": {str(k): v for k, v in expected.items()},
            "interpretation": [
                "FUN_180383320 calls both ring insertions with sentinel for nonpublished branches.",
                "FUN_1803839d0 advances shared next index on insertion even when old and new are sentinel.",
                "R62 candidate_prefix simulates only two insertions per observed period, not failed ticks.",
            ],
        },
        "synthetic_state_demonstration": demonstration,
        "limited_one_gap_search": {
            "capacities_inclusive": [23, 128], "phases_per_capacity": "0..capacity-23",
            "hidden_ticks_m_inclusive": "0..2*capacity", "phase_capacity_settings": tested,
            "observed_12th_f6_bits": f"{y_words[11]:08x}", "exact_hits": hits,
            "interpretation": "No hit in this restricted family; does not rule out other hidden-tick patterns or mechanisms.",
        },
        "production_changed": False,
        "limitations": [
            "Poll change lists are not a complete invocation log; equal sampled values can hide ticks.",
            "R62 prefix comparison remains reproducible under its explicit two-insertions-per-period premise.",
            "The native divergence remains unexplained; no runtime trace of every invocation was captured.",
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
    d = report["synthetic_state_demonstration"]
    s = report["limited_one_gap_search"]
    print(f"OK {SCHEMA}: settings={s['phase_capacity_settings']} hits={s['exact_hits']} "
          f"next_without={d['next_index_without_hidden_tick']} next_with={d['next_index_with_one_hidden_tick']} "
          f"json_sha256={hashlib.sha256(raw).hexdigest()}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
