#!/usr/bin/env python3
"""Freeze a strict ASCII evidence table from native vectors.

Standard library only.  This script never loads the DLL: it validates the
frozen output of the original native oracle and the fresh instrumented-native
supplement, then independently replays the checked control flow, including
the final internal counter that the public native ABI does not return.
"""

from __future__ import annotations

import argparse
import collections
import csv
import hashlib
import io
import os
from pathlib import Path
import re
import sys

MASK = 0xFFFFFFFF
INT32_MIN = -0x80000000
INT32_MAX = 0x7FFFFFFF
MIN_COUNTER = -128
COUNTER_STOP = 10

OK = 0
UNSUPPORTED_COUNTER = 1
INVALID_COUNT = 2
NULL_VALUES = 3
INVALID_INITIAL = 4
UNSAFE_INTERMEDIATE_POSITION = 5
DIVISION_OVERFLOW = 6
STATUS_NAMES = {
    OK: "ok",
    UNSUPPORTED_COUNTER: "unsupported_counter",
    INVALID_COUNT: "invalid_count",
    NULL_VALUES: "null_values",
    INVALID_INITIAL: "invalid_initial",
    UNSAFE_INTERMEDIATE_POSITION: "unsafe_intermediate_position",
    DIVISION_OVERFLOW: "division_overflow",
}

ORACLE_HEADER = [
    "row_id", "case_id", "group", "cpu_flag", "n", "pos", "counter",
    "value_count", "values_hex", "native", "portable", "status",
    "supported", "match", "array_unchanged", "note",
]
SUPP_HEADER = [
    "probe_id", "group", "pointer", "n_bits", "initial_bits",
    "counter_bits", "values_bits", "native_value_bits",
    "native_final_counter_bits", "original_value_bits",
    "original_matches_copy", "input_unchanged",
]
TSV_HEADER = [
    "id", "origin", "group", "case_id", "cpu_flag", "n_bits",
    "initial_bits", "input_counter_bits", "values_bits",
    "native_value_bits", "expected_status_hex", "expected_value_bits",
    "expected_final_counter_bits",
]
LOWER_HEX8 = re.compile(r"^[0-9a-f]{8}$")
LOWER_HEX2 = re.compile(r"^[0-9a-f]{2}$")
GROUP_RE = re.compile(r"^[a-z0-9_]+$")
DECIMAL_RE = re.compile(r"^(0|[1-9][0-9]*)$")


def u32(value: int) -> int:
    return value & MASK


def s32(value: int) -> int:
    value &= MASK
    return value - 0x100000000 if value & 0x80000000 else value


def trunc_div(numerator: int, denominator: int) -> int:
    """Integer division toward zero, independent of Python // semantics."""
    quotient = abs(numerator) // abs(denominator)
    return -quotient if (numerator < 0) != (denominator < 0) else quotient


class DivisionTrap(Exception):
    pass


def weighted_piece(piece: list[int]) -> tuple[int, bool]:
    """Return (signed result, zero_sum) or raise for native #DE."""
    total = 0
    weighted_total = 0
    for index, value in enumerate(piece):
        raw = u32(value)
        total = (total + raw) & MASK
        weighted_total = (weighted_total + index * raw) & MASK
    length = len(piece)
    if total == 0:
        return trunc_div(length, 2), True
    numerator = s32(weighted_total)
    denominator = s32(total)
    if numerator == INT32_MIN and denominator == -1:
        raise DivisionTrap
    return trunc_div(numerator, denominator), False


def replay(values: list[int], count: int, initial: int, counter: int,
           pointer_null: bool, tags: collections.Counter | None = None
           ) -> tuple[int, int, int]:
    """Independent control-flow replay returning (status, value, counter)."""
    def tag(name: str) -> None:
        if tags is not None:
            tags[name] += 1

    # Entry test precedes count, position, pointer, and all reads.
    if counter > COUNTER_STOP:
        tag("entry_noop_counter_gt10")
        return OK, initial, counter
    if count < 0:
        tag("reject_invalid_count")
        return INVALID_COUNT, 0, 0
    if count == 0:
        if initial > 0:
            tag("reject_initial_above_zero_for_empty")
            return INVALID_INITIAL, 0, 0
        if counter < MIN_COUNTER:
            tag("reject_unsupported_counter")
            return UNSUPPORTED_COUNTER, 0, 0
        tag("empty_count_negative_initial" if initial < 0 else
            "empty_count_zero_initial")
        return OK, 0, counter
    if pointer_null:
        tag("reject_null_values")
        return NULL_VALUES, 0, 0
    if initial > count:
        tag("reject_initial_above_count")
        return INVALID_INITIAL, 0, 0
    if counter < MIN_COUNTER:
        tag("reject_unsupported_counter")
        return UNSUPPORTED_COUNTER, 0, 0
    if not -0x80000000 <= initial <= 0x7FFFFFFF:
        raise AssertionError("initial outside int32")
    if len(values) != count:
        raise AssertionError("value storage length")

    position = initial
    state = counter
    changed_split_seen = False
    weighted_nonzero_seen = False
    last_increment_kind = ""
    steps = 0
    try:
        while True:
            steps += 1
            if steps > 200:
                raise AssertionError("accepted counter domain exceeded bound")
            if position < 0:
                direct_value, zero_sum = weighted_piece(values[:count])
                position = direct_value
                tag("weighted_zero_sum" if zero_sum else "weighted_nonzero")
                if zero_sum:
                    tag("direct_zero_sum_after_changed_split"
                        if changed_split_seen else
                        "direct_zero_sum_without_changed_split")
                    if state < 0:
                        tag("zero_sum_with_negative_counter")
                    tag("final_direct_zero_sum")
                    if position < 0:
                        tag("final_negative")
                    if position > count:
                        tag("final_above_count")
                    return OK, position, state
                weighted_nonzero_seen = True
                if state < 0:
                    tag("weighted_nonzero_negative_counter_exit")
                    tag("final_weighted_nonzero")
                    if position < 0:
                        tag("final_negative")
                    if position > count:
                        tag("final_above_count")
                    return OK, position, state
                last_increment_kind = "weighted"
            else:
                if position > count:
                    tag("reject_unsafe_intermediate_position")
                    return UNSAFE_INTERMEDIATE_POSITION, 0, 0
                left, _ = weighted_piece(values[:position])
                right, _ = weighted_piece(values[position:count])
                combined = s32(u32(left) + u32(right) + u32(position) + 1)
                nxt = trunc_div(combined, 2)
                tag("split")
                if nxt == position:
                    tag("fixed_point_after_changed_split"
                        if changed_split_seen else
                        "fixed_point_without_changed_split")
                    tag("final_fixed_point")
                    if position < 0:
                        tag("final_negative")
                    if position > count:
                        tag("final_above_count")
                    return OK, position, state
                position = nxt
                changed_split_seen = True
                last_increment_kind = "split"

            state = s32(u32(state) + 1)
            if state > COUNTER_STOP:
                tag("exhaust_after_" + last_increment_kind)
                tag("final_exhausted")
                if weighted_nonzero_seen:
                    tag("path_included_nonzero_weighted")
                if position < 0:
                    tag("final_negative")
                if position > count:
                    tag("final_above_count")
                return OK, position, state
    except DivisionTrap:
        tag("reject_division_overflow")
        return DIVISION_OVERFLOW, 0, 0


def parse_values_hex(text: str, *, lowercase: bool = False
                     ) -> tuple[list[int], bool]:
    if text == "-":
        return [], True
    tokens = text.split(" ")
    if not tokens or any(token == "" for token in tokens):
        raise ValueError("empty or doubled space in values")
    values: list[int] = []
    for token in tokens:
        if len(token) != 8:
            raise ValueError("values token width")
        if lowercase:
            if not LOWER_HEX8.fullmatch(token):
                raise ValueError("values token is not lowercase fixed hex")
        else:
            if not re.fullmatch(r"[0-9A-Fa-f]{8}", token):
                raise ValueError("oracle values token width/hex")
        values.append(s32(int(token, 16)))
    return values, False


def load_oracle(path: Path, tags: collections.Counter) -> tuple[
        list[dict], dict, bytes]:
    raw = path.read_bytes()
    text = raw.decode("utf-8-sig")
    reader = csv.DictReader(io.StringIO(text, newline=""))
    if reader.fieldnames != ORACLE_HEADER:
        raise ValueError("unexpected original oracle header")
    rows = list(reader)
    if len(rows) != 15725:
        raise ValueError(f"expected 15725 original oracle rows, got {len(rows)}")
    by_case: dict[int, list[dict]] = collections.OrderedDict()
    canonical: list[dict] = []
    native_only_rows = 0
    for row in rows:
        if None in row or any(value is None for value in row.values()):
            raise ValueError("ragged original oracle row")
        case_id = int(row["case_id"])
        count = int(row["n"])
        initial = int(row["pos"])
        counter = int(row["counter"])
        native = int(row["native"])
        for number in (case_id, count, initial, counter, native):
            if not -(1 << 31) <= number <= (1 << 31) - 1:
                raise ValueError("original oracle integer outside int32")
        values, _ = parse_values_hex(row["values_hex"])
        if int(row["value_count"]) != len(values):
            raise ValueError("original oracle value_count mismatch")
        item = {
            "case_id": case_id,
            "group": row["group"],
            "cpu_flag": row["cpu_flag"],
            "n": count,
            "initial": initial,
            "counter": counter,
            "values": values,
            "native": native,
            "supported": row["supported"],
        }
        if item["group"] != "empty_or_negative_length" and count < 0:
            raise ValueError("unexpected negative n outside its group")
        pointer_null = len(values) == 0
        status, expected, final_counter = replay(
            values, count, initial, counter, pointer_null, tags)
        if row["supported"] == "1":
            if status != OK or native != expected:
                raise ValueError(
                    f"old native mismatch case={case_id} flag={row['cpu_flag']}: "
                    f"native={native} replay={expected} status={status}")
        elif row["supported"] == "0":
            if status != INVALID_COUNT or count >= 0 or initial >= 0:
                raise ValueError("unexpected unsupported old oracle row")
            # These are deliberately native-only evidence rows: the native
            # weighted zero-sum path computes trunc(count/2) without reads.
            if native != trunc_div(count, 2):
                raise ValueError("old native-only negative count artifact")
            native_only_rows += 1
        else:
            raise ValueError("bad supported flag in original oracle")
        item["status"] = status
        item["expected"] = expected
        item["final_counter"] = final_counter
        by_case.setdefault(case_id, []).append(item)
        if row["cpu_flag"] == "5":
            canonical.append(item)

    if len(by_case) != 3145 or len(canonical) != 3145:
        raise ValueError("original oracle case/canonical count mismatch")
    for case_id, items in by_case.items():
        if len(items) != 5 or collections.Counter(
                item["cpu_flag"] for item in items) != collections.Counter(
                ["5", "0", "1", "2", "3"]):
            raise ValueError(f"case {case_id} lacks five CPU-mode entries")
        signature = {(item["group"], item["n"], item["initial"],
                      item["counter"], tuple(item["values"]), item["native"],
                      item["status"]) for item in items}
        if len(signature) != 1:
            raise ValueError(f"case {case_id} differs across CPU modes")
    if native_only_rows != 30:
        raise ValueError("expected 30 native-only original rows")
    stats = {
        "oracle_bytes": len(raw),
        "oracle_sha256": hashlib.sha256(raw).hexdigest(),
        "oracle_rows_checked": len(rows),
        "oracle_cases": len(by_case),
        "oracle_canonical_rows": len(canonical),
        "oracle_native_only_rows": native_only_rows,
    }
    return canonical, stats, raw


def load_supplement(path: Path, tags: collections.Counter) -> tuple[
        list[dict], dict, bytes]:
    raw = path.read_bytes()
    text = raw.decode("ascii")
    if "\r" in text or not text.endswith("\n"):
        raise ValueError("supplement must be LF-terminated ASCII")
    lines = text.splitlines()
    if not lines or lines[0].split(",") != SUPP_HEADER:
        raise ValueError("unexpected supplement header")
    records: list[dict] = []
    for number, line in enumerate(lines[1:], 1):
        fields = line.split(",")
        if len(fields) != len(SUPP_HEADER):
            raise ValueError(f"supplement field count at line {number + 1}")
        (probe_id, group, pointer, n_bits, initial_bits, counter_bits,
         values_bits, native_value_bits, native_counter_bits,
         original_value_bits, matches, unchanged) = fields
        if not DECIMAL_RE.fullmatch(probe_id) or int(probe_id) != number:
            raise ValueError("supplement probe_id sequence")
        if not GROUP_RE.fullmatch(group):
            raise ValueError("supplement group")
        if pointer not in ("null", "array"):
            raise ValueError("supplement pointer kind")
        for field in (n_bits, initial_bits, counter_bits, native_value_bits,
                      native_counter_bits, original_value_bits):
            if not LOWER_HEX8.fullmatch(field):
                raise ValueError("supplement hex width/case")
        if group == "probe_direct_wrap_zero":
            # One of the correction-critical native rows is also fixed as an
            # explicit human expectation, not just accepted from replay.
            count_check = s32(int(n_bits, 16))
            initial_check = s32(int(initial_bits, 16))
            counter_check = s32(int(counter_bits, 16))
            if (values_bits == "00000008 0000000b ffffffed" and
                    count_check == 3 and initial_check == -1 and
                    -128 <= counter_check <= 10):
                if (native_value_bits, native_counter_bits) != (
                        "00000001", counter_bits):
                    raise ValueError("critical native zero-sum evidence")
        values, pointer_null = parse_values_hex(values_bits, lowercase=True)
        count = s32(int(n_bits, 16))
        initial = s32(int(initial_bits, 16))
        counter = s32(int(counter_bits, 16))
        native_value = s32(int(native_value_bits, 16))
        native_counter = s32(int(native_counter_bits, 16))
        if pointer == "null" and not pointer_null:
            raise ValueError("null pointer with encoded values")
        if pointer == "array":
            if pointer_null or len(values) != count or count <= 0:
                raise ValueError("array pointer/value count mismatch")
        if matches != "1" or unchanged != "1":
            raise ValueError("supplement native copy/input integrity flag")
        if original_value_bits != native_value_bits:
            raise ValueError("original and instrumented native value differ")
        status, expected, final_counter = replay(
            values, count, initial, counter, pointer_null, tags)
        if status == OK:
            if expected != native_value or final_counter != native_counter:
                raise ValueError(
                    f"supplement replay mismatch probe={probe_id} {group}: "
                    f"replay=({expected},{final_counter}) "
                    f"native=({native_value},{native_counter})")
        elif status == INVALID_COUNT:
            # Native-only safe artifact retained as rejected by the checked
            # API.  Validate both native observations independently.
            if native_value != trunc_div(count, 2) or native_counter != counter:
                raise ValueError("supplement native-only negative artifact")
        else:
            raise ValueError(f"unexpected supplement status {status}")
        records.append({
            "probe_id": int(probe_id),
            "origin": "probe",
            "group": group,
            "case_id": int(probe_id),
            "pointer_null": pointer_null,
            "count": count,
            "initial": initial,
            "counter": counter,
            "values": values,
            "native_bits": int(native_value_bits, 16),
            "status": status,
            "expected": expected,
            "final_counter": final_counter,
        })
    if not records:
        raise ValueError("empty supplement")
    stats = {
        "supplement_bytes": len(raw),
        "supplement_sha256": hashlib.sha256(raw).hexdigest(),
        "supplement_rows_checked": len(records),
        "supplement_ok": sum(row["status"] == OK for row in records),
        "supplement_invalid_count": sum(
            row["status"] == INVALID_COUNT for row in records),
    }
    return records, stats, raw


def bits(value: int) -> str:
    return f"{u32(value):08x}"


def encode_tsv(canonical: list[dict], supplement: list[dict]) -> bytes:
    lines = ["\t".join(TSV_HEADER)]
    for record in canonical:
        if record["status"] not in (OK, INVALID_COUNT):
            raise ValueError("unsupported expected status for frozen row")
        fields = [
            str(len(lines)), "oracle", record["group"],
            str(record["case_id"]), "05", bits(record["n"]),
            bits(record["initial"]), bits(record["counter"]),
            "-" if not record["values"] else
            " ".join(bits(value) for value in record["values"]),
            bits(record["native"]), f"{record['status']:02x}",
            bits(record["expected"]), bits(record["final_counter"]),
        ]
        lines.append("\t".join(fields))
    for record in supplement:
        if record["status"] not in (OK, INVALID_COUNT):
            raise ValueError("unsupported probe expected status")
        fields = [
            str(len(lines)), "probe", record["group"],
            str(record["case_id"]), "05", bits(record["count"]),
            bits(record["initial"]), bits(record["counter"]),
            "-" if not record["values"] else
            " ".join(bits(value) for value in record["values"]),
            f"{record['native_bits']:08x}", f"{record['status']:02x}",
            bits(record["expected"]), bits(record["final_counter"]),
        ]
        lines.append("\t".join(fields))
    encoded = ("\n".join(lines) + "\n").encode("ascii")
    if b"\r" in encoded or any(byte > 0x7F for byte in encoded):
        raise ValueError("frozen TSV is not strict LF ASCII")
    return encoded


def validate_frozen(data: bytes, tags: collections.Counter | None = None
                    ) -> dict:
    text = data.decode("ascii")
    if "\r" in text or not text.endswith("\n"):
        raise ValueError("frozen TSV must be LF ASCII ending in LF")
    lines = text.splitlines()
    if not lines or lines[0].split("\t") != TSV_HEADER:
        raise ValueError("frozen TSV header mismatch")
    stats: collections.Counter = collections.Counter()
    previous_id = 0
    for line in lines[1:]:
        fields = line.split("\t")
        if len(fields) != len(TSV_HEADER):
            raise ValueError("frozen TSV field count")
        (id_text, origin, group, case_text, cpu_flag, n_bits,
         initial_bits, counter_bits, values_bits, native_bits,
         status_hex, expected_bits, expected_counter_bits) = fields
        if not DECIMAL_RE.fullmatch(id_text) or int(id_text) != previous_id + 1:
            raise ValueError("frozen TSV id sequence")
        previous_id = int(id_text)
        if origin not in ("oracle", "probe"):
            raise ValueError("frozen TSV origin")
        if not GROUP_RE.fullmatch(group):
            raise ValueError("frozen TSV group")
        if not DECIMAL_RE.fullmatch(case_text):
            raise ValueError("frozen TSV case id")
        if cpu_flag != "05" or not LOWER_HEX2.fullmatch(cpu_flag):
            raise ValueError("frozen TSV CPU flag")
        for field in (n_bits, initial_bits, counter_bits, native_bits,
                      expected_bits, expected_counter_bits):
            if not LOWER_HEX8.fullmatch(field):
                raise ValueError("frozen TSV hex width/case")
        if not LOWER_HEX2.fullmatch(status_hex) or status_hex not in (
                "00", "02"):
            raise ValueError("frozen TSV expected status")
        values, pointer_null = parse_values_hex(values_bits, lowercase=True)
        count = s32(int(n_bits, 16))
        initial = s32(int(initial_bits, 16))
        counter = s32(int(counter_bits, 16))
        native_value = s32(int(native_bits, 16))
        expected = s32(int(expected_bits, 16))
        final_counter = s32(int(expected_counter_bits, 16))
        status = int(status_hex, 16)
        if count > 0 and not values:
            if not (origin == "probe" and status == OK and counter > 10):
                raise ValueError("frozen TSV missing values")
        elif len(values) != max(count, 0):
            raise ValueError("frozen TSV values count")
        if values and pointer_null:
            raise ValueError("frozen TSV values with null")
        computed, value, final = replay(
            values, count, initial, counter, pointer_null, tags)
        if computed != status:
            raise ValueError("frozen TSV replay status mismatch")
        if status == OK:
            if value != expected or final != final_counter:
                raise ValueError("frozen TSV replay value/counter mismatch")
            if native_value != expected:
                raise ValueError("frozen TSV native value mismatch")
            stats["ok_rows"] += 1
            stats["counter_changed"] += final != counter
            stats["negative_value"] += expected < 0
            stats["value_above_count"] += expected > count
        else:
            if (count >= 0 or expected != 0 or final_counter != 0 or
                    native_value != trunc_div(count, 2)):
                raise ValueError("frozen TSV invalid-count row semantics")
            stats["invalid_count_rows"] += 1
        stats["rows"] += 1
        stats["origin_" + origin] += 1
    if not stats["rows"]:
        raise ValueError("empty frozen TSV")
    return dict(stats)


def main() -> int:
    tools_dir = Path(__file__).resolve().parent
    workspace_dir = tools_dir.parent.parent
    evidence_dir = (
        workspace_dir / "unified" / "explore" / "agents" / "w385ed0"
    )
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--source", type=Path,
        default=evidence_dir / "oracle_vectors.csv",
        help="original 15,725-row native oracle CSV")
    parser.add_argument(
        "--supplement", type=Path,
        default=evidence_dir / "stage" / "evidence" /
        "native_probe_supplement.csv",
        help="fresh DLL probe CSV emitted by native_state_probe.exe")
    parser.add_argument(
        "--output", type=Path,
        default=workspace_dir / "portable" / "testdata" /
        "native_upstream_weighted_state_vectors.tsv")
    parser.add_argument(
        "--check", action="store_true",
        help="do not write; require the existing output to be byte-identical")
    args = parser.parse_args()
    tags: collections.Counter = collections.Counter()
    canonical, oracle_stats, _ = load_oracle(args.source, tags)
    supplement, supp_stats, _ = load_supplement(args.supplement, tags)
    expected_bytes = encode_tsv(canonical, supplement)
    if args.check:
        actual = args.output.read_bytes()
        if actual != expected_bytes:
            raise ValueError("frozen TSV is not reproducible byte-for-byte")
        data = actual
        action = "verified-existing"
    else:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        temporary = args.output.with_name(args.output.name + ".tmp")
        temporary.write_bytes(expected_bytes)
        os.replace(temporary, args.output)
        data = args.output.read_bytes()
        if data != expected_bytes:
            raise ValueError("written frozen TSV differs from expected bytes")
        action = "written"
    frozen_stats = validate_frozen(data, tags)
    digest = hashlib.sha256(data).hexdigest()
    print(f"mode={action} output_bytes={len(data)} sha256={digest}")
    print(" ".join(f"{key}={value}" for key, value in oracle_stats.items()))
    print(" ".join(f"{key}={value}" for key, value in supp_stats.items()))
    print(" ".join(f"{key}={value}" for key, value in frozen_stats.items()))
    print("coverage_tags " + " ".join(
        f"{key}={tags[key]}" for key in sorted(tags)))
    # These tags are reachable by native evidence.  No native row exercises
    # the API-only rejection branches (nor the hardware #DE); the C++ staged
    # validator has separate fixed expectations for those calls.
    required = {
        "entry_noop_counter_gt10", "direct_zero_sum_without_changed_split",
        "direct_zero_sum_after_changed_split", "weighted_nonzero",
        "weighted_nonzero_negative_counter_exit", "fixed_point_without_changed_split",
        "fixed_point_after_changed_split", "exhaust_after_split",
        "exhaust_after_weighted", "final_exhausted", "final_negative",
        "final_above_count", "empty_count_negative_initial",
        "empty_count_zero_initial", "reject_invalid_count",
    }
    missing = sorted(required - set(tags))
    if missing:
        print("missing_coverage_tags=" + ",".join(missing))
        return 1
    print("RESULT=PASS")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, KeyError) as error:
        print(f"RESULT=FAIL: {error}", file=sys.stderr)
        sys.exit(1)
