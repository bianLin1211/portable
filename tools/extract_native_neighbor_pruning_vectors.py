#!/usr/bin/env python3
"""Strictly replay and freeze direct-native vectors for U32 neighbor pruning.

Stdlib-only research/fixture tool. It never loads the DLL and never calls the C++
portable module. The independent Python snapshot formula is:

    keep = v != 0 and ((R and not L) or (not R and (L or U or D)))

with out-of-bounds neighbors false and all R/L/U/D/v read from the pre-call
matrix. Usage:

    python extract_native_neighbor_pruning_vectors.py RAW_CAPTURE.tsv FROZEN.tsv
    python extract_native_neighbor_pruning_vectors.py RAW_CAPTURE.tsv FROZEN.tsv --check

The raw capture must come from stage/tools/native_capture_neighbor_pruning.cpp.
Output bytes are deterministic (ASCII, LF, no timestamp or absolute path).
"""

import hashlib
import re
import sys
from pathlib import Path

INT32_MAX = 2_147_483_647
U32_MOD = 1 << 32

EXPECTED_META_ORDER = [
    "format",
    "version",
    "producer",
    "upstream_dll_name",
    "upstream_dll_size",
    "upstream_dll_sha256",
    "upstream_rva",
    "upstream_preferred_va",
    "u32_hex",
    "row_count",
    "object_checks",
]
EXPECTED_META = {
    "format": "vibra.native-neighbor-pruning-capture",
    "version": "1",
    "producer": "stage/tools/native_capture_neighbor_pruning.cpp",
    "upstream_dll_name": "ViEngine.dll",
    "upstream_dll_size": "5109760",
    "upstream_dll_sha256": "5b58bde149b27d0d48acae17304d8cd98d67d09cbea929e8b81b6635c3de977f",
    "upstream_rva": "0x386630",
    "upstream_preferred_va": "0x180386630",
    "u32_hex": "8-lowercase-hex-digits-msb-first-per-element-concatenated",
    "object_checks": "pass",
}
HEADER_COLUMNS = [
    "id",
    "mode",
    "width",
    "height",
    "object_group",
    "object_call_index",
    "input_u32_hex",
    "native_output_u32_hex",
]
EXPECTED_GROUP_COUNTS = {1: 8, 2: 25, 3: 16, 4: 160}
GROUP_MODES = {
    1: {"seed_hand"},
    2: {"solid", "bit_pattern", "degenerate"},
    3: {"object_reuse"},
    4: {"random_boundary"},
}
REQUIRED_IDS = {
    "seed_1x1_zero",
    "seed_1x1_one",
    "seed_1x1_signbit",
    "seed_3x3_single_center_spike",
    "seed_1x4_vertical_run",
    "seed_7x1_horizontal_run",
    "seed_3x3_diagonal_only",
    "seed_5x5_plus",
    "solid_5x5_1to25",
    "solid_5x5_constant_ffffffff",
    "solid_2x2_all_nonzero",
    "solid_2x5_all_nonzero",
    "solid_4x3_all_nonzero",
    "solid_3x3_all_nonzero",
    "bit_3x1_sign_ff_sign",
    "bit_5x1_byte_positions",
    "bit_1x5_vertical_specials",
    "bit_4x4_mixed_specials",
    "bit_2x8_run_mixed",
    "bit_3x3_all_signbit",
    "bit_7x1_nan_payload_run",
    "narrow_1x16_all_nonzero",
    "narrow_16x1_all_nonzero",
    "narrow_1x16_alternating_specials",
    "narrow_16x1_alternating_specials",
    "narrow_1x16_vertical_runs_of_four",
    "narrow_16x1_horizontal_runs_of_four",
    "narrow_1x2_zero_then_value",
    "narrow_2x1_value_then_zero",
    "narrow_1x2_vertical_pair",
    "narrow_2x1_horizontal_pair",
    "narrow_6x1_run_then_isolated",
    "narrow_1x6_vertical_run_then_isolated",
    "reuse_01_1x1_signbit",
    "reuse_04_7x1_horizontal_run",
    "reuse_07_5x5_solid_const",
    "reuse_10_5x5_checker",
    "reuse_11_1x256_blocks4",
    "reuse_12_256x1_blocks4",
    "reuse_13_64x64_pattern_a",
    "reuse_15_64x64_pattern_b",
    "reuse_16_32x24_return",
    "random_000_1x1",
    "random_039_32x16",
    "random_159_32x16",
}

RE_ID = re.compile(r"^[a-z][a-z0-9_]*$")
RE_POS_DEC = re.compile(r"^[1-9][0-9]*$")
RE_NONNEG_DEC = re.compile(r"^(0|[1-9][0-9]*)$")
RE_GROUP = re.compile(r"^[1-4]$")
RE_HEX = re.compile(r"^[0-9a-f]+$")


class CaptureError(Exception):
    pass


def check(cond, message):
    if not cond:
        raise CaptureError(message)


def parse_raw(raw_bytes):
    check(b"\r" not in raw_bytes, "raw capture contains CR; only LF is accepted")
    check(raw_bytes.endswith(b"\n"), "raw capture is missing its final LF")
    try:
        text = raw_bytes.decode("ascii")
    except UnicodeDecodeError as exc:
        raise CaptureError("raw capture is not pure ASCII") from exc
    lines = text.split("\n")
    check(lines[-1] == "", "raw capture final-LF structure is invalid")
    lines.pop()

    metadata = {}
    meta_order = []
    at = 0
    while at < len(lines) and lines[at].startswith("#"):
        line = lines[at]
        check("=" in line, "malformed metadata line %d" % (at + 1))
        key, value = line[1:].split("=", 1)
        check(key not in metadata, "duplicate metadata key %r" % key)
        metadata[key] = value
        meta_order.append(key)
        at += 1
    check(meta_order == EXPECTED_META_ORDER, "metadata keys/order differ from the frozen raw format")
    for key, expected in EXPECTED_META.items():
        check(metadata.get(key) == expected, "metadata %s mismatch: %r" % (key, metadata.get(key)))
    check(at < len(lines), "raw capture has no column header")
    check(lines[at] == "\t".join(HEADER_COLUMNS), "raw column header mismatch")
    at += 1
    check(at < len(lines), "raw capture has no rows")
    expected_row_count = int(metadata["row_count"])
    check(len(lines) - at == expected_row_count, "row_count metadata differs from actual rows")

    rows = []
    ids = set()
    next_call = {1: 0, 2: 0, 3: 0, 4: 0}
    previous_group = 0
    for line_no, line in enumerate(lines[at:], start=at + 1):
        fields = line.split("\t")
        check(len(fields) == 8, "line %d: expected 8 tab-separated fields" % line_no)
        case_id, mode, width_s, height_s, group_s, call_s, input_hex, native_hex = fields
        check(RE_ID.fullmatch(case_id) is not None, "line %d: bad case id %r" % (line_no, case_id))
        check(RE_ID.fullmatch(mode) is not None, "line %d: bad mode %r" % (line_no, mode))
        check(case_id not in ids, "line %d: duplicate case id %r" % (line_no, case_id))
        ids.add(case_id)
        check(RE_POS_DEC.fullmatch(width_s) is not None, "line %d: non-canonical width %r" % (line_no, width_s))
        check(RE_POS_DEC.fullmatch(height_s) is not None, "line %d: non-canonical height %r" % (line_no, height_s))
        width = int(width_s)
        height = int(height_s)
        check(width <= INT32_MAX and height <= INT32_MAX, "line %d: dimension exceeds INT32_MAX" % line_no)
        n = width * height
        check(n <= INT32_MAX, "line %d: width*height exceeds INT32_MAX" % line_no)
        check(RE_GROUP.fullmatch(group_s) is not None, "line %d: bad object_group %r" % (line_no, group_s))
        group = int(group_s)
        check(RE_NONNEG_DEC.fullmatch(call_s) is not None, "line %d: non-canonical object_call_index %r" % (line_no, call_s))
        call_index = int(call_s)
        check(group >= previous_group, "line %d: object groups are not contiguous/in order" % line_no)
        previous_group = group
        check(call_index == next_call[group], "line %d: object_call_index is not the next sequential index for group %d" % (line_no, group))
        next_call[group] += 1
        check(mode in GROUP_MODES[group], "line %d: mode %r does not belong to object group %d" % (line_no, mode, group))

        expected_hex_len = 8 * n
        check(len(input_hex) == expected_hex_len and RE_HEX.fullmatch(input_hex) is not None,
              "line %d: input hex is not %d lowercase digits" % (line_no, expected_hex_len))
        check(len(native_hex) == expected_hex_len and RE_HEX.fullmatch(native_hex) is not None,
              "line %d: native output hex is not %d lowercase digits" % (line_no, expected_hex_len))
        input_values = [int(input_hex[k:k + 8], 16) for k in range(0, len(input_hex), 8)]
        native_values = [int(native_hex[k:k + 8], 16) for k in range(0, len(native_hex), 8)]
        rows.append({
            "line_no": line_no,
            "id": case_id,
            "mode": mode,
            "width": width,
            "height": height,
            "group": group,
            "call": call_index,
            "input": input_values,
            "native": native_values,
            "native_hex": native_hex,
        })

    check(len(rows) == expected_row_count, "parsed row count mismatch")
    for group, expected in EXPECTED_GROUP_COUNTS.items():
        check(next_call[group] == expected, "group %d call count %d != %d" % (group, next_call[group], expected))
    missing = sorted(REQUIRED_IDS - ids)
    check(not missing, "required regression cases missing: %s" % ", ".join(missing))
    return rows


def replay(values, width, height):
    """Independent per-cell snapshot reference (no cascade, pure integer bits)."""
    n = width * height
    check(len(values) == n, "reference replay input length mismatch")
    out = [0] * n

    def nonzero(x, y):
        return 0 <= x < width and 0 <= y < height and values[y * width + x] != 0

    for y in range(height):
        for x in range(width):
            v = values[y * width + x]
            if v == 0:
                continue
            left = nonzero(x - 1, y)
            right = nonzero(x + 1, y)
            up = nonzero(x, y - 1)
            down = nonzero(x, y + 1)
            keep = (right and not left) or ((not right) and (left or up or down))
            out[y * width + x] = v if keep else 0
    return out


def hand_checks(by_id, rows):
    """A few transparent algebraic expectations independent of the replay loop."""
    def input_of(case_id):
        return by_id[case_id]["input"]

    def output_of(case_id):
        return by_id[case_id]["native"]

    def solid_expected(case_id, keep_columns=None, all_keep=False):
        case = by_id[case_id]
        w, h, values = case["width"], case["height"], case["input"]
        if all_keep:
            expected = list(values)
        else:
            keep = set(keep_columns)
            expected = [values[y * w + x] if x in keep else 0 for y in range(h) for x in range(w)]
        check(output_of(case_id) == expected, "hand check failed for %s" % case_id)

    check(output_of("seed_1x1_zero") == [0], "1x1 zero hand check failed")
    check(output_of("seed_1x1_one") == [0], "1x1 nonzero isolated hand check failed")
    check(output_of("seed_1x1_signbit") == [0], "1x1 0x80000000 isolated hand check failed")
    check(output_of("seed_3x3_single_center_spike") == [0] * 9, "single center spike hand check failed")
    check(output_of("seed_3x3_diagonal_only") == [0] * 9, "diagonal-only hand check failed")
    check(output_of("seed_1x4_vertical_run") == [0, 7, 7, 0], "vertical run hand check failed")
    check(output_of("seed_7x1_horizontal_run") == [0, 1, 0, 1, 0, 0, 0], "horizontal run hand check failed")
    plus_expected = [0, 0, 1, 0, 0, 0, 0, 2, 0, 0, 3, 0, 0, 0, 7, 0, 0, 8, 0, 0, 0, 0, 9, 0, 0]
    check(output_of("seed_5x5_plus") == plus_expected, "5x5 plus hand check failed")

    solid_expected("solid_5x5_1to25", keep_columns={0, 4})
    solid_expected("solid_5x5_constant_ffffffff", keep_columns={0, 4})
    solid_expected("solid_2x2_all_nonzero", all_keep=True)
    solid_expected("solid_2x5_all_nonzero", all_keep=True)
    solid_expected("solid_4x3_all_nonzero", keep_columns={0, 3})
    solid_expected("solid_3x3_all_nonzero", keep_columns={0, 2})

    # Bit-pattern rows: nonzero is tested from raw 32-bit words, never floats/ints.
    check(output_of("bit_3x1_sign_ff_sign") == [0x80000000, 0, 0x80000000], "signbit 3x1 hand check failed")
    check(output_of("bit_5x1_byte_positions") == [0x01000000, 0, 0, 0, 0x80000000], "byte-position hand check failed")
    check(output_of("bit_1x5_vertical_specials") == input_of("bit_1x5_vertical_specials"), "1x5 specials hand check failed")
    check(output_of("bit_7x1_nan_payload_run") == [0, 0x7FC00000, 0, 0, 0, 0x80000000, 0], "NaN payload run hand check failed")

    check(output_of("narrow_1x16_all_nonzero") == input_of("narrow_1x16_all_nonzero"), "width=1 all-nonzero hand check failed")
    expected_16x1 = [0] * 16
    expected_16x1[0] = input_of("narrow_16x1_all_nonzero")[0]
    expected_16x1[15] = input_of("narrow_16x1_all_nonzero")[15]
    check(output_of("narrow_16x1_all_nonzero") == expected_16x1, "height=1 all-nonzero hand check failed")
    check(output_of("narrow_1x16_alternating_specials") == [0] * 16, "vertical isolated alternating hand check failed")
    check(output_of("narrow_16x1_alternating_specials") == [0] * 16, "horizontal isolated alternating hand check failed")
    check(output_of("narrow_1x16_vertical_runs_of_four") == input_of("narrow_1x16_vertical_runs_of_four"), "vertical runs-of-four hand check failed")
    runs_h = input_of("narrow_16x1_horizontal_runs_of_four")
    expected_runs_h = [runs_h[i] if (i % 4 in (0, 3)) else 0 for i in range(16)]
    check(output_of("narrow_16x1_horizontal_runs_of_four") == expected_runs_h, "horizontal runs-of-four hand check failed")
    check(output_of("narrow_1x2_zero_then_value") == [0, 0], "1x2 zero/value hand check failed")
    check(output_of("narrow_2x1_value_then_zero") == [0, 0], "2x1 value/zero hand check failed")
    check(output_of("narrow_1x2_vertical_pair") == [0x80000000, 0xFFFFFFFF], "1x2 vertical pair hand check failed")
    check(output_of("narrow_2x1_horizontal_pair") == [0x80000000, 0xFFFFFFFF], "2x1 horizontal pair hand check failed")
    check(output_of("narrow_6x1_run_then_isolated") == [1, 0, 0, 4, 0, 0], "6x1 run then isolated hand check failed")
    check(output_of("narrow_1x6_vertical_run_then_isolated") == [1, 2, 3, 4, 0, 0], "1x6 vertical run then isolated hand check failed")

    check(output_of("reuse_10_5x5_checker") == [0] * 25, "checkerboard all-isolated hand check failed")
    checker_const = by_id["reuse_07_5x5_solid_const"]
    expected_const = [0xA5A5A5A5 if x in (0, 4) else 0 for _y in range(5) for x in range(5)]
    check(checker_const["native"] == expected_const, "reused 5x5 constant hand check failed")

    # Vertical width=1 blocks of four survive in full; the same sequence as one
    # horizontal row keeps only each block's two endpoints.
    vertical = by_id["reuse_11_1x256_blocks4"]
    horizontal = by_id["reuse_12_256x1_blocks4"]
    check(vertical["input"] == horizontal["input"], "blocks4 transpose pair input mismatch")
    check(vertical["native"] == vertical["input"], "width=1 blocks4 should all survive")
    expected_h = [value if (i % 8 in (0, 3)) else 0 for i, value in enumerate(horizontal["input"])]
    check(horizontal["native"] == expected_h, "height=1 blocks4 should keep only block endpoints")
    return True


def build_frozen(raw_bytes, raw_sha256, rows, by_id):
    cell_count = sum(len(row["input"]) for row in rows)
    count_text = ",".join("%d:%d" % (g, EXPECTED_GROUP_COUNTS[g]) for g in sorted(EXPECTED_GROUP_COUNTS))
    out = [
        "#format=vibra.neighbor-pruning-native-vectors",
        "#version=1",
        "#upstream_dll_name=ViEngine.dll",
        "#upstream_dll_size=5109760",
        "#upstream_dll_sha256=" + EXPECTED_META["upstream_dll_sha256"],
        "#upstream_runtime_rva=0x386630",
        "#upstream_preferred_imagebase_va=0x180386630",
        "#semantic=in-place uint32 bits; keep iff v!=0 && ((R&&!L)||(!R&&(L||U||D))); OOB neighbors false; snapshot only",
        "#u32_hex=8-lowercase-hex-digits-msb-first-per-element-concatenated",
        "#case_order=object_group,object_call_index",
        "#case_count=%d" % len(rows),
        "#cell_count=%d" % cell_count,
        "#groups=" + count_text,
        "#independent_replay=pass",
        "#raw_capture_sha256=" + raw_sha256,
        "\t".join(HEADER_COLUMNS),
    ]
    for row in rows:
        out.append("\t".join([
            row["id"],
            row["mode"],
            str(row["width"]),
            str(row["height"]),
            str(row["group"]),
            str(row["call"]),
            row["input_hex"],
            row["native_hex"],
        ]))
    text = "\n".join(out) + "\n"
    payload = text.encode("ascii")
    check(payload.endswith(b"\n"), "internal frozen payload error")
    return payload, cell_count


def main(argv):
    args = list(argv[1:])
    check_mode = False
    if "--check" in args:
        check_mode = True
        args.remove("--check")
    if len(args) != 2:
        sys.stderr.write("usage: extract_native_neighbor_pruning_vectors.py RAW_CAPTURE.tsv FROZEN.tsv [--check]\n")
        return 2
    raw_path = Path(args[0])
    frozen_path = Path(args[1])
    try:
        raw_bytes = raw_path.read_bytes()
        raw_sha256 = hashlib.sha256(raw_bytes).hexdigest()
        rows = parse_raw(raw_bytes)
        by_id = {row["id"]: row for row in rows}
        # Keep the original field; parse_raw intentionally did not retain the
        # input hex length separately, so recover it from the bit values.
        for row in rows:
            row["input_hex"] = "".join("%08x" % value for value in row["input"])
            check(len(row["input"]) == row["width"] * row["height"], "internal input length mismatch for " + row["id"])

        mismatches = 0
        cells = 0
        for row in rows:
            expected = replay(row["input"], row["width"], row["height"])
            cells += len(expected)
            if expected != row["native"]:
                for index, (want, got) in enumerate(zip(expected, row["native"])):
                    if want != got:
                        mismatches += 1
                        if mismatches <= 8:
                            x, y = index % row["width"], index // row["width"]
                            sys.stderr.write(
                                "REPLAY_MISMATCH id=%s x=%d y=%d input=%08x replay=%08x native=%08x\n"
                                % (row["id"], x, y, row["input"][index], want, got))
        check(mismatches == 0, "native/reference replay mismatches: %d" % mismatches)
        hand_checks(by_id, rows)
        check(cells == 23885, "frozen total cell count mismatch: %d" % cells)
        payload, cell_count = build_frozen(raw_bytes, raw_sha256, rows, by_id)
        frozen_sha256 = hashlib.sha256(payload).hexdigest()
        summary = ("replay: PASS rows=%d cells=%d groups=%s mismatches=0 hand_checks=PASS raw_sha256=%s frozen_size=%d frozen_sha256=%s"
                   % (len(rows), cell_count,
                      ",".join("%d:%d" % (g, EXPECTED_GROUP_COUNTS[g]) for g in sorted(EXPECTED_GROUP_COUNTS)),
                      raw_sha256, len(payload), frozen_sha256))
        if check_mode:
            check(frozen_path.is_file(), "frozen output does not exist for --check: %s" % frozen_path)
            existing = frozen_path.read_bytes()
            if existing != payload:
                sys.stderr.write("FROZEN_DIFF: existing file is not byte-identical to deterministic extraction\n")
                return 1
            print(summary)
            print("stable-freeze check: PASS (byte-identical existing file)")
            return 0
        frozen_path.parent.mkdir(parents=True, exist_ok=True)
        frozen_path.write_bytes(payload)
        check(frozen_path.read_bytes() == payload, "written frozen file read-back mismatch")
        print(summary)
        print("wrote: %s" % frozen_path)
        return 0
    except CaptureError as exc:
        sys.stderr.write("EXTRACT_ERROR: %s\n" % exc)
        return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
