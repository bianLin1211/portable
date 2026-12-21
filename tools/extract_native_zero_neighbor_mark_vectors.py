#!/usr/bin/env python3
"""Independently recheck captured native observations and freeze test vectors.

Python 3 standard library only. This tool never loads ViEngine.dll and never
produces a native answer: it reads captures made by the research oracle,
recomputes every answer from a small independent snapshot model, and only then
projects the verified bytes into a compact deterministic TSV.

Default paths resolve in the repository checkout after integration into
portable/tools:
  evidence: unified/explore/agents/w3867d0/evidence (read only)
  output:   portable/testdata/native_upstream_zero_neighbor_mark_vectors.tsv

Use --check to recompute without overwriting and require byte-identical output.
"""

import argparse
import hashlib
import struct
import sys
from pathlib import Path


INT32_MAX = 2_147_483_647
FNV_OFFSET = 0xCBF29CE484222325
FNV_PRIME = 0x100000001B3
FNV_MASK = 0xFFFFFFFFFFFFFFFF

PORTABLE_ROOT = Path(__file__).resolve().parents[1]
REPOSITORY_ROOT = PORTABLE_ROOT.parent
DEFAULT_EVIDENCE = (
    REPOSITORY_ROOT / "unified" / "explore" / "agents" / "w3867d0" / "evidence"
)
DEFAULT_OUTPUT = (
    PORTABLE_ROOT / "testdata" / "native_upstream_zero_neighbor_mark_vectors.tsv"
)

COLUMNS = [
    "kind",
    "id",
    "width",
    "height",
    "calls",
    "masks",
    "expected_changed",
    "changed_masks",
    "fnv1a64",
    "input_hex",
    "expected_hex",
    "native_source",
]

# Captures are immutable research inputs. These pins protect provenance as well
# as the independently checked values; a legitimate recapture must be reviewed
# and these pins updated deliberately.
PINNED_SHA256 = {
    "oracle_cases.tsv": "05b40a413d902b6113f073eb9f2e0fcff15c6d94bd580045b05fcd84aac5b226",
    "oracle_exhaustive.tsv": "8ba074a6f46657d7d6201ccc22ac37840f444d632023b42edf56db7834f323e1",
    "oracle_guard.tsv": "26c899804cd5bc3c8741d8ddc85be8a69c2b5be58e878789ab5d51780a979832",
    "cases/exhaustive_3x3.out.bin": "d10bbef5d0c1dc223972a72de33cb733017b4eb24c60287bbc9c2d8a73bb4760",
    "cases/exhaustive_3x4.out.bin": "bea3402438faecdbf6fc8e5a62482411f5ff2f7409048663e0829c96c16e2fdd",
    "cases/exhaustive_4x4.out.bin": "00fc95ec0f379bbf51bdb4ccfbff8df9a68245e8dfe3913044fdb7096a0d75b9",
    "cases/guard_head_6x5.out.bin": "f59b22f71d8c3c562573e64ac5480287c949b2c8dde6c663cbfb2221bf15bc56",
    "cases/guard_tail_6x5.out.bin": "f59b22f71d8c3c562573e64ac5480287c949b2c8dde6c663cbfb2221bf15bc56",
}


class ValidationError(RuntimeError):
    pass


def require(condition, message):
    if not condition:
        raise ValidationError(message)


def sha256(raw):
    return hashlib.sha256(raw).hexdigest()


def fnv1a64(raw):
    value = FNV_OFFSET
    for byte in raw:
        value ^= byte
        value = (value * FNV_PRIME) & FNV_MASK
    return value


def values_to_raw(values):
    return b"" if not values else struct.pack("<{}i".format(len(values)), *values)


def raw_to_values(raw):
    require(len(raw) % 4 == 0, "raw int32 payload length is not a multiple of four")
    return [] if not raw else list(struct.unpack("<{}i".format(len(raw) // 4), raw))


def reference_once(values, width, height):
    """Independent mathematical model, deliberately not the C++ implementation."""
    require(width >= 0 and height >= 0, "negative dimensions in reference input")
    require(
        width == 0 or height <= INT32_MAX // width,
        "reference product exceeds int32",
    )
    count = width * height
    require(len(values) == count, "reference input length does not match shape")
    if count == 0 or width < 3 or height < 3:
        return list(values)
    result = list(values)
    for row in range(1, height - 1):
        for col in range(1, width - 1):
            here = row * width + col
            neighbors = (
                values[here - 1],
                values[here + 1],
                values[here - width],
                values[here + width],
            )
            if values[here] == 0 and any(value != 0 for value in neighbors):
                result[here] = 128
    return result


def reference_calls(values, width, height, calls):
    require(calls >= 1, "reference call count must be positive")
    result = list(values)
    for _ in range(calls):
        result = reference_once(result, width, height)
    return result


def load_tsv(path):
    raw = path.read_bytes()
    text = raw.decode("utf-8")
    # Native capture TSVs may use CRLF. Normalize only that exact pair; a bare
    # carriage return remains a malformed capture.
    require("\r" not in text.replace("\r\n", ""), "bare carriage return in capture TSV")
    text = text.replace("\r\n", "\n")
    lines = text.split("\n")
    require(lines and lines[-1] == "", "capture TSV must end with a newline")
    lines.pop()
    require(all(line != "" for line in lines), "malformed capture TSV")
    header = lines[0].split("\t")
    rows = []
    for number, line in enumerate(lines[1:], 2):
        fields = line.split("\t")
        require(
            len(fields) == len(header),
            "capture TSV field count mismatch at line {}".format(number),
        )
        rows.append(dict(zip(header, fields)))
    return header, rows


def parse_capture_int(row, field):
    text = row[field]
    require(
        text and (text == "0" or (text.isdigit() and not text.startswith("0"))),
        "non-canonical capture integer in field {}".format(field),
    )
    return int(text)


def check_pins(evidence):
    actual = {}
    for relative, expected in PINNED_SHA256.items():
        path = evidence / relative
        require(path.is_file(), "missing pinned capture: {}".format(relative))
        raw = path.read_bytes()
        digest = sha256(raw)
        require(
            digest == expected,
            "pinned capture SHA256 mismatch: {} ({})".format(relative, digest),
        )
        actual[relative] = {"bytes": len(raw), "sha256": digest}
    return actual


def row_checks(fields):
    require(len(fields) == len(COLUMNS), "frozen TSV field count mismatch")
    for name, value in zip(COLUMNS, fields):
        require("\t" not in value and "\n" not in value and "\r" not in value, "TSV delimiter in field")
        value.encode("ascii")
        if name not in ("input_hex", "expected_hex"):
            require(value != "", "unexpected empty metadata field {}".format(name))


def vector_row(kind, case_id, width, height, calls, expected_changed,
               input_raw, expected_raw, native_source):
    require(kind in ("vector", "guard"), "internal vector kind error")
    require(len(input_raw) == width * height * 4, "vector input byte count mismatch")
    require(len(expected_raw) == len(input_raw), "vector output byte count mismatch")
    fields = [
        kind,
        case_id,
        str(width),
        str(height),
        str(calls),
        "-",
        str(expected_changed),
        "-",
        "{:016x}".format(fnv1a64(expected_raw)),
        input_raw.hex(),
        expected_raw.hex(),
        native_source,
    ]
    row_checks(fields)
    return fields


def bundle_row(case_id, width, height, masks, total_changes, changed_masks,
               outputs_fnv, native_source):
    fields = [
        "bundle",
        case_id,
        str(width),
        str(height),
        "-",
        str(masks),
        str(total_changes),
        str(changed_masks),
        "{:016x}".format(outputs_fnv),
        "-",
        "-",
        native_source,
    ]
    row_checks(fields)
    return fields


def representative_masks(width, height):
    """Small deterministic subset covering singles, rings and checkerboards."""
    bits = width * height
    full = (1 << bits) - 1
    chosen = {0, full}
    chosen.update(1 << index for index in range(bits))
    even = sum(1 << index for index in range(bits)
               if ((index % width) + (index // width)) % 2 == 0)
    chosen.add(even)
    chosen.add(full ^ even)
    chosen.add(sum(1 << col for col in range(width)))  # top edge sources
    chosen.add(sum(1 << (row * width) for row in range(height)))  # left edge
    interior = sum(
        1 << (row * width + col)
        for row in range(1, height - 1)
        for col in range(1, width - 1)
    )
    chosen.add(interior)
    chosen.add(full ^ interior)  # border ring only
    cx, cy = width // 2, height // 2
    center = cy * width + cx
    cross = ((1 << (center - 1)) | (1 << (center + 1)) |
             (1 << (center - width)) | (1 << (center + width)))
    chosen.add(cross)  # center remains zero with four live neighbors
    return sorted(chosen)


def extract(evidence):
    pins = check_pins(evidence)
    rows = []
    seen_ids = set()

    def add_vector(kind, case_id, width, height, calls, input_raw, expected_raw,
                   expected_changed, source):
        require(case_id not in seen_ids, "duplicate case id {}".format(case_id))
        seen_ids.add(case_id)
        rows.append(
            vector_row(kind, case_id, width, height, calls, expected_changed,
                       input_raw, expected_raw, source)
        )

    # All 35 ordinary native calls are rechecked, including the large random
    # case that is intentionally not embedded in the compact TSV.
    regular_header, regular = load_tsv(evidence / "oracle_cases.tsv")
    require(regular_header == [
        "id", "width", "height", "calls", "changed", "hash_in", "hash_out",
        "canary", "exception", "input_file", "output_file", "note",
    ], "ordinary capture header changed")
    require(len(regular) == 35, "expected 35 ordinary native captures")
    regular_seen = set()
    embedded_regular = 0
    for captured in regular:
        case_id = captured["id"]
        require(case_id not in regular_seen, "duplicate native capture id")
        regular_seen.add(case_id)
        require(captured["canary"] == "ok" and captured["exception"] == "0",
                "native canary/exception failure in {}".format(case_id))
        width = parse_capture_int(captured, "width")
        height = parse_capture_int(captured, "height")
        calls = parse_capture_int(captured, "calls")
        require(width >= 0 and height >= 0 and calls >= 1, "invalid native case shape")
        require(width == 0 or height <= INT32_MAX // width, "native case product overflow")
        count = width * height
        raw_in = (evidence / captured["input_file"]).read_bytes()
        raw_out = (evidence / captured["output_file"]).read_bytes()
        require(len(raw_in) == count * 4 and len(raw_out) == count * 4,
                "native raw size mismatch in {}".format(case_id))
        require("{:016x}".format(fnv1a64(raw_in)) == captured["hash_in"],
                "native input FNV mismatch in {}".format(case_id))
        require("{:016x}".format(fnv1a64(raw_out)) == captured["hash_out"],
                "native output FNV mismatch in {}".format(case_id))
        model = reference_calls(raw_to_values(raw_in), width, height, calls)
        require(values_to_raw(model) == raw_out,
                "independent model differs from native output in {}".format(case_id))
        changed = sum(
            before != after
            for before, after in zip(raw_to_values(raw_in), raw_to_values(raw_out))
        )
        require(changed == parse_capture_int(captured, "changed"),
                "native changed count mismatch in {}".format(case_id))
        if case_id != "random_sparse_320x240":
            add_vector("vector", case_id, width, height, calls, raw_in, raw_out,
                       changed, "evidence/" + captured["output_file"])
            embedded_regular += 1

    # Native guard-word probes use the same frozen smoke input.
    guard_header, guards = load_tsv(evidence / "oracle_guard.tsv")
    require(guard_header == [
        "id", "width", "height", "exception", "hash_out", "output_file",
    ], "guard capture header changed")
    require(len(guards) == 2, "expected head and tail guard captures")
    smoke = next(row for row in regular if row["id"] == "smoke_6x5")
    smoke_in = (evidence / smoke["input_file"]).read_bytes()
    smoke_values = raw_to_values(smoke_in)
    require(len(smoke_values) == 30 and smoke_values[2 * 6 + 2] == 1 and
            sum(value != 0 for value in smoke_values) == 1,
            "guard input is not the documented one-source 6x5 smoke fixture")
    for captured in guards:
        require(captured["exception"] == "0", "native guard exception")
        require(parse_capture_int(captured, "width") == 6 and
                parse_capture_int(captured, "height") == 5, "guard shape mismatch")
        raw_out = (evidence / captured["output_file"]).read_bytes()
        require(len(raw_out) == 30 * 4, "guard raw size mismatch")
        require("{:016x}".format(fnv1a64(raw_out)) == captured["hash_out"],
                "guard native FNV mismatch")
        require(values_to_raw(reference_once(raw_to_values(smoke_in), 6, 5)) == raw_out,
                "guard expected data differs from independent smoke replay")
        guard_changes = sum(
            before != after
            for before, after in zip(raw_to_values(smoke_in), raw_to_values(raw_out))
        )
        require(guard_changes == 4, "guard capture must show four smoke output changes")
        add_vector("guard", captured["id"], 6, 5, 1, smoke_in, raw_out, guard_changes,
                   "evidence/" + captured["output_file"])

    # Recompute every exhaustive native mask. Only compact samples and whole-set
    # digest/count rows are projected into the frozen TSV.
    exhaustive_header, exhaustive = load_tsv(evidence / "oracle_exhaustive.tsv")
    require(exhaustive_header == [
        "id", "width", "height", "bits", "masks", "changed_masks",
        "total_changes", "hash_outputs", "canary", "exception", "output_file",
    ], "exhaustive capture header changed")
    require([parse_capture_int(row, "masks") for row in exhaustive] == [512, 4096, 65536],
            "unexpected exhaustive suite")
    exhaustive_total_masks = 0
    sample_count = 0
    total_rows_without_bundles = len(rows)
    for captured in exhaustive:
        require(captured["canary"] == "ok" and captured["exception"] == "0",
                "exhaustive native canary/exception failure")
        case_id = captured["id"]
        width = parse_capture_int(captured, "width")
        height = parse_capture_int(captured, "height")
        bits = parse_capture_int(captured, "bits")
        masks = parse_capture_int(captured, "masks")
        require(bits == width * height and masks == 1 << bits and masks > 0,
                "exhaustive geometry mismatch")
        count = bits
        raw = (evidence / captured["output_file"]).read_bytes()
        require(len(raw) == masks * count * 4, "exhaustive raw size mismatch")
        require("{:016x}".format(fnv1a64(raw)) == captured["hash_outputs"],
                "exhaustive native FNV mismatch")
        expected = bytearray()
        changed_masks = 0
        total_changes = 0
        for mask in range(masks):
            values = [(mask >> index) & 1 for index in range(bits)]
            native = raw_to_values(raw[mask * count * 4:(mask + 1) * count * 4])
            model = reference_once(values, width, height)
            require(native == model,
                    "native differs from model at {} mask {}".format(case_id, mask))
            changed = sum(before != after for before, after in zip(values, native))
            if changed:
                changed_masks += 1
                total_changes += changed
            expected.extend(values_to_raw(model))
        require(bytes(expected) == raw,
                "exhaustive aggregate replay differs from native for {}".format(case_id))
        require(changed_masks == parse_capture_int(captured, "changed_masks") and
                total_changes == parse_capture_int(captured, "total_changes"),
                "exhaustive native count mismatch")
        require(case_id not in seen_ids, "duplicate exhaustive case id")
        seen_ids.add(case_id)
        rows.append(
            bundle_row(case_id, width, height, masks, total_changes, changed_masks,
                       fnv1a64(raw), "evidence/" + captured["output_file"])
        )
        exhaustive_total_masks += masks
        for mask in representative_masks(width, height):
            raw_in = values_to_raw([(mask >> index) & 1 for index in range(bits)])
            raw_out = raw[mask * count * 4:(mask + 1) * count * 4]
            model_out = values_to_raw(
                reference_once(raw_to_values(raw_in), width, height)
            )
            require(raw_out == model_out, "exhaustive sample model mismatch")
            changed = sum(before != after for before, after in
                          zip(raw_to_values(raw_in), raw_to_values(raw_out)))
            add_vector(
                "vector", "exh_{}x{}_mask_{:05d}".format(width, height, mask),
                width, height, 1, raw_in, raw_out, changed,
                "evidence/{}#mask={}".format(captured["output_file"], mask),
            )
            sample_count += 1

    require(embedded_regular == 34, "unexpected embedded ordinary case count")
    require(exhaustive_total_masks == 70144, "unexpected exhaustive mask total")

    text = "\t".join(COLUMNS) + "\n" + "".join("\t".join(row) + "\n" for row in rows)
    payload = text.encode("ascii")
    # Reparse the exact bytes before returning; freezing is deterministic.
    require(payload.endswith(b"\n") and b"\r" not in payload, "bad frozen newline")
    parsed_lines = payload.decode("ascii").splitlines()
    require(len(parsed_lines) == len(rows) + 1, "frozen line count mismatch")
    for number, line in enumerate(parsed_lines[1:], 1):
        fields = line.split("\t")
        row_checks(fields)
        require(fields[0] in ("vector", "guard", "bundle"), "bad frozen row kind")
        require(parsed_lines[0].split("\t") == COLUMNS, "bad frozen header")
    counts = {
        "verified_regular_native": len(regular),
        "embedded_regular_vectors": embedded_regular,
        "omitted_large_regular": ["random_sparse_320x240"],
        "verified_guards": len(guards),
        "verified_exhaustive_masks": exhaustive_total_masks,
        "exhaustive_samples": sample_count,
        "bundle_digest_rows": len(exhaustive),
        "total_vector_rows": len(rows) - len(exhaustive),
        "total_bundles": len(exhaustive),
        "total_frozen_data_rows": len(rows),
        "tsv_bytes": len(payload),
        "tsv_sha256": sha256(payload),
    }
    return payload, counts, pins


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--evidence-dir", type=Path, default=DEFAULT_EVIDENCE)
    parser.add_argument("--output", type=Path, default=DEFAULT_OUTPUT)
    parser.add_argument("--check", action="store_true")
    args = parser.parse_args(argv)
    try:
        payload, counts, pins = extract(args.evidence_dir.resolve())
        if args.check:
            require(args.output.is_file(), "frozen TSV does not exist for --check")
            existing = args.output.read_bytes()
            require(existing == payload,
                    "frozen TSV differs from deterministic recomputation")
            print("CHECK_OK frozen bytes identical")
        else:
            args.output.parent.mkdir(parents=True, exist_ok=True)
            args.output.write_bytes(payload)
            require(args.output.read_bytes() == payload, "write verification failed")
            print("WROTE " + str(args.output))
    except (ValidationError, OSError, UnicodeError) as exc:
        print("ERROR " + str(exc), file=sys.stderr)
        return 2

    print("PINNED_CAPTURES")
    for relative in sorted(pins):
        print("  {} bytes={} sha256={}".format(
            relative, pins[relative]["bytes"], pins[relative]["sha256"]))
    for key in sorted(counts):
        print("{}: {}".format(key, counts[key]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
