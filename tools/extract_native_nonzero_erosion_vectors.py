#!/usr/bin/env python3
"""Independent replay/check of observed MSVC x64 baseline records.

stdlib-only, Python 3.8+. This does not load or execute a DLL. The raw ledger
contains direct native observations; this tool reconstructs the expected
snapshot semantics from scratch, checks every row, and emits/verifies the
canonical frozen TSV byte-for-byte.
"""

import argparse
import hashlib
import json
import re
import struct
import sys
from pathlib import Path


BASELINE_SHA256 = "5b58bde149b27d0d48acae17304d8cd98d67d09cbea929e8b81b6635c3de977f"
GUARD_WORDS = 64
SENTINEL = -1515890086  # signed int32 with little-endian bits 0xA5A55A5A
SENTINEL_BYTES = b"\x5a\x5a\xa5\xa5"
HEX_RE = re.compile(r"[0-9a-f]+")
CASE_RE = re.compile(r"[A-Za-z0-9_.-]+")
INT_RE = re.compile(r"-?(?:0|[1-9][0-9]*)")
UINT_RE = re.compile(r"(?:0|[1-9][0-9]*)")

COMMON_HEADER = [
    "# baseline_sha256=" + BASELINE_SHA256,
    "# rva=0x3869A0",
    "# guard_words=64",
    "# sentinel_i32=0xA5A55A5A",
    "# layout=guarded-row-major-i32-little-endian-hex",
]
RAW_HEADER = [
    "# vibra-native-nonzero-erosion-raw-v1",
    *COMMON_HEADER,
    "call\tcase\twidth\theight\tpass\tguard_ok\tnative_changed\tinput_le_hex\toutput_le_hex",
]
FROZEN_HEADER = [
    "# vibra-native-nonzero-erosion-frozen-v1",
    *COMMON_HEADER,
    "# replay=original-snapshot-before-write; pass=1-first-call; pass=2-second-call-on-pass-1-output",
    "record\tcase\twidth\theight\tpass\tinput_le_hex\toutput_le_hex",
]


class LedgerError(ValueError):
    pass


def expect(condition, message):
    if not condition:
        raise LedgerError(message)


def parse_unsigned(text, where):
    expect(bool(UINT_RE.fullmatch(text)), where + ": noncanonical unsigned integer")
    return int(text)


def parse_signed(text, where):
    expect(bool(INT_RE.fullmatch(text)), where + ": noncanonical signed integer")
    return int(text)


def split_lines(data):
    expect(data.endswith(b"\n"), "ledger: missing final LF")
    expect(b"\r" not in data and b"\x00" not in data, "ledger: CR/NUL not allowed")
    try:
        text = data.decode("ascii")
    except UnicodeDecodeError as error:
        raise LedgerError("ledger: non-ASCII content") from error
    return text.split("\n")[:-1]


def parse_hex_memory(text, width, height, where):
    words = GUARD_WORDS * 2 + width * height
    expect(len(text) == words * 8, where + ": hex length does not match guarded dimensions")
    expect(bool(HEX_RE.fullmatch(text)), where + ": hex must use lowercase [0-9a-f] only")
    raw = bytes.fromhex(text)
    memory = list(struct.unpack("<{}i".format(words), raw))
    expect(memory[:GUARD_WORDS] == [SENTINEL] * GUARD_WORDS, where + ": leading guard changed")
    expect(memory[-GUARD_WORDS:] == [SENTINEL] * GUARD_WORDS, where + ": trailing guard changed")
    return memory


def apply_once(memory, width, height):
    """Independent literal snapshot builder, including untouched guard words."""
    output = list(memory)
    for row in range(1, height - 1):
        for column in range(1, width - 1):
            index = GUARD_WORDS + row * width + column
            center = memory[index]
            if center == 0:
                continue
            if (memory[index - width] == 0 or memory[index + width] == 0 or
                    memory[index - 1] == 0 or memory[index + 1] == 0):
                output[index] = 0
    return output


def changed_count(before, after):
    expect(len(before) == len(after), "snapshot length mismatch")
    return sum(a != b for a, b in zip(before, after))


def check_record_sequence(records, where):
    seen = {}
    last = None
    for expected_index, record in enumerate(records, 1):
        expect(record["index"] == expected_index, where + ": nonconsecutive record/call index")
        case = record["case"]
        pass_number = record["pass"]
        if pass_number == 1:
            expect(case not in seen, where + ": duplicate case " + case)
            seen[case] = record
        else:
            expect(case in seen, where + ": pass 2 without pass 1 for " + case)
            expect(seen[case]["pass"] == 1 and seen[case]["pass2"] is None,
                   where + ": invalid repeated pass 2 for " + case)
            expect(last is not None and last is seen[case],
                   where + ": pass 2 is not immediately after its pass 1 for " + case)
            expect(seen[case]["width"] == record["width"] and seen[case]["height"] == record["height"],
                   where + ": pass 2 dimensions changed for " + case)
            expect(record["input"] == seen[case]["output"],
                   where + ": pass 2 input differs from pass 1 output for " + case)
            seen[case]["pass2"] = record
        last = record
    return seen


def summary(records):
    first = [record for record in records if record["pass"] == 1]
    second = [record for record in records if record["pass"] == 2]
    cells = sum(record["width"] * record["height"] for record in records)
    changed = sum(record["changed"] for record in records)
    return {
        "rows": len(records),
        "cases": len(first),
        "firstCalls": len(first),
        "secondCalls": len(second),
        "elementsIncludingSecondPasses": cells,
        "changedCells": changed,
        "maxWidth": max(record["width"] for record in records),
        "maxHeight": max(record["height"] for record in records),
    }


def parse_raw(data):
    lines = split_lines(data)
    expect(len(lines) > len(RAW_HEADER), "raw: missing records")
    expect(lines[:len(RAW_HEADER)] == RAW_HEADER, "raw: header mismatch")
    records = []
    seen = {}
    last = None
    for line_number, line in enumerate(lines[len(RAW_HEADER):], len(RAW_HEADER) + 1):
        where = "raw line {} ".format(line_number)
        fields = line.split("\t")
        expect(len(fields) == 9, where + ": expected 9 tab-separated fields")
        call_text, case, w_text, h_text, pass_text, guard_text, changed_text, input_hex, output_hex = fields
        call = parse_unsigned(call_text, where + "call")
        expect(call == len(records) + 1, where + ": nonconsecutive native call index")
        expect(bool(CASE_RE.fullmatch(case)), where + ": invalid case identifier")
        width = parse_signed(w_text, where + "width")
        height = parse_signed(h_text, where + "height")
        expect(width >= 0 and height >= 0 and width * height <= 2**31 - 1,
               where + ": dimensions outside native tested domain")
        pass_number = parse_unsigned(pass_text, where + "pass")
        expect(pass_number in (1, 2), where + ": pass must be 1 or 2")
        expect(guard_text == "1", where + ": native guard flag was not 1")
        native_changed = parse_unsigned(changed_text, where + "native_changed")
        before = parse_hex_memory(input_hex, width, height, where + "input")
        after = parse_hex_memory(output_hex, width, height, where + "output")
        expect(changed_count(before, after) == native_changed,
               where + ": native_changed does not match observed bytes")
        rebuilt = apply_once(before, width, height)
        expect(after == rebuilt, where + ": native output disagrees with independent snapshot replay")
        record = {"index": call, "case": case, "width": width, "height": height, "pass": pass_number,
                  "input": before, "output": after, "changed": native_changed, "pass2": None,
                  "input_hex": input_hex, "output_hex": output_hex}
        if pass_number == 1:
            expect(case not in seen, where + ": duplicate pass 1 case " + case)
            seen[case] = record
        else:
            expect(case in seen, where + ": pass 2 without pass 1 for " + case)
            first = seen[case]
            expect(first["pass2"] is None and last is first,
                   where + ": pass 2 is not immediately after its sole pass 1 for " + case)
            expect((width, height) == (first["width"], first["height"]),
                   where + ": pass 2 dimensions changed")
            expect(before == first["output"], where + ": pass 2 input differs from pass 1 output")
            first["pass2"] = record
        records.append(record)
        last = record
    return records


def canonical_from_raw(raw_data):
    records = parse_raw(raw_data)
    output_lines = list(FROZEN_HEADER)
    for record in records:
        output_lines.append("\t".join([
            str(record["index"]), record["case"], str(record["width"]), str(record["height"]),
            str(record["pass"]), record["input_hex"], record["output_hex"],
        ]))
    return ("\n".join(output_lines) + "\n").encode("ascii")


def parse_frozen(data):
    lines = split_lines(data)
    expect(len(lines) > len(FROZEN_HEADER), "frozen: missing records")
    expect(lines[:len(FROZEN_HEADER)] == FROZEN_HEADER, "frozen: header mismatch")
    records = []
    for line_number, line in enumerate(lines[len(FROZEN_HEADER):], len(FROZEN_HEADER) + 1):
        where = "frozen line {} ".format(line_number)
        fields = line.split("\t")
        expect(len(fields) == 7, where + ": expected 7 tab-separated fields")
        index_text, case, w_text, h_text, pass_text, input_hex, output_hex = fields
        index = parse_unsigned(index_text, where + "record")
        expect(index == len(records) + 1, where + ": nonconsecutive record index")
        expect(bool(CASE_RE.fullmatch(case)), where + ": invalid case identifier")
        width = parse_signed(w_text, where + "width")
        height = parse_signed(h_text, where + "height")
        expect(width >= 0 and height >= 0 and width * height <= 2**31 - 1,
               where + ": dimensions outside native tested domain")
        pass_number = parse_unsigned(pass_text, where + "pass")
        expect(pass_number in (1, 2), where + ": pass must be 1 or 2")
        before = parse_hex_memory(input_hex, width, height, where + "input")
        after = parse_hex_memory(output_hex, width, height, where + "output")
        rebuilt = apply_once(before, width, height)
        expect(after == rebuilt, where + ": output disagrees with independent snapshot replay")
        records.append({"index": index, "case": case, "width": width, "height": height, "pass": pass_number,
                        "input": before, "output": after, "changed": changed_count(before, after),
                        "input_hex": input_hex, "output_hex": output_hex, "pass2": None})
    check_record_sequence(records, "frozen")
    return records


def digest(data):
    return hashlib.sha256(data).hexdigest()


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    subparsers = parser.add_subparsers(dest="action", required=True)
    generate = subparsers.add_parser("generate", help="verify raw native bytes and emit canonical frozen TSV")
    generate.add_argument("--raw", required=True, type=Path)
    generate.add_argument("--frozen", required=True, type=Path)
    generate.add_argument("--receipt", type=Path)
    verify = subparsers.add_parser("verify", help="independently replay frozen TSV; optionally check raw byte-for-byte")
    verify.add_argument("--frozen", required=True, type=Path)
    verify.add_argument("--raw", type=Path)
    args = parser.parse_args(argv)
    try:
        if args.action == "generate":
            raw_data = args.raw.read_bytes()
            frozen_data = canonical_from_raw(raw_data)
            args.frozen.parent.mkdir(parents=True, exist_ok=True)
            args.frozen.write_bytes(frozen_data)
            records = parse_frozen(frozen_data)
            expect(canonical_from_raw(raw_data) == frozen_data, "generation: non-deterministic canonical bytes")
            computed_summary = summary(records)
            report = {
                "result": "PASS", "action": "generate", "rawSHA256": digest(raw_data),
                "rawBytes": len(raw_data), "frozenSHA256": digest(frozen_data),
                "frozenBytes": len(frozen_data), "model": "original-snapshot-before-write",
                **computed_summary,
            }
            if args.receipt:
                args.receipt.parent.mkdir(parents=True, exist_ok=True)
                args.receipt.write_bytes((json.dumps(report, sort_keys=True, indent=2) + "\n").encode("utf-8"))
        else:
            frozen_data = args.frozen.read_bytes()
            records = parse_frozen(frozen_data)
            report = {
                "result": "PASS", "action": "verify", "frozenSHA256": digest(frozen_data),
                "frozenBytes": len(frozen_data), "model": "original-snapshot-before-write",
                **summary(records),
            }
            if args.raw:
                raw_data = args.raw.read_bytes()
                expect(canonical_from_raw(raw_data) == frozen_data,
                       "raw/frozen mismatch after canonical deterministic conversion")
                expect(raw_data.endswith(b"\n") and b"\r" not in raw_data, "raw: noncanonical newlines")
                raw_records = parse_raw(raw_data)
                expect([r["input"] for r in raw_records] == [r["input"] for r in records] and
                       [r["output"] for r in raw_records] == [r["output"] for r in records],
                       "raw/frozen semantic record mismatch")
                report.update({"rawSHA256": digest(raw_data), "rawBytes": len(raw_data),
                               "rawFrozenByteIdentical": True})
    except (LedgerError, OSError) as error:
        print("EXTRACTION_FAILED: " + str(error), file=sys.stderr)
        return 1
    print(json.dumps(report, sort_keys=True))
    return 0


if __name__ == "__main__":
    sys.exit(main())
