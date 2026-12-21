"""Read-only audit of one bounded, live Windows SDK memory capture.

This checks the captured bytes and the callback JSON from the same probe run.
It does not load the DLL, initialize the SDK, or treat every record array as
an exported variable.  Only exact callback/array identities are recorded.
"""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import struct
import sys


SCHEMA = "vibra.native-live-record-audit/v1"
DLL_SHA256 = "5b58bde149b27d0d48acae17304d8cd98d67d09cbea929e8b81b6635c3de977f"
STRIDE = 0x518
RECORD_COUNT = 33
VECTOR_BYTES = STRIDE * RECORD_COUNT
LOW_FIELDS = (0x168, 0x198, 0x1C8, 0x1F8)
HIGH_FIELDS = (0x348, 0x378, 0x3A8, 0x3D8)
FIELDS = LOW_FIELDS + HIGH_FIELDS
ACTIVE_RECORDS = (0, 11, 22)

# IDs present in this capture whose 256 returned raw entries equal a record
# array exactly.  VB0=123 and FB0=136 are the two B0 series of interest.
EXACT_IDENTITIES = {
    122: (0, 0x1C8), 123: (0, 0x3A8),
    124: (11, 0x1C8), 125: (11, 0x3A8),
    126: (22, 0x1C8), 127: (22, 0x3A8),
    131: (11, 0x198), 132: (11, 0x378),
    133: (22, 0x198), 134: (22, 0x378),
    135: (0, 0x1F8), 136: (0, 0x3D8),
    137: (11, 0x1F8), 138: (11, 0x3D8),
    139: (22, 0x1F8), 140: (22, 0x3D8),
}


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def read_vector(path: Path) -> tuple[int, int, bytes]:
    raw = path.read_bytes()
    if len(raw) < 32:
        raise ValueError(f"short vector snapshot: {path}")
    start, end, ok, got = struct.unpack_from("<QQQQ", raw, 0)
    if ok != 1 or got != len(raw) - 32 or got != VECTOR_BYTES or end - start != VECTOR_BYTES:
        raise ValueError(f"unexpected vector snapshot shape: {path}")
    return start, end, raw[32:]


def read_arrays(path: Path) -> dict[tuple[int, int, int], list[int]]:
    raw = path.read_bytes()
    cursor = 0
    result = {}
    while cursor < len(raw):
        if len(raw) - cursor < 36:
            raise ValueError("truncated array metadata")
        start, record, field, count, ok, got = struct.unpack_from("<QIIQIQ", raw, cursor)
        cursor += 36
        if count != 256 or ok != 1 or got != 1024 or len(raw) - cursor < got:
            raise ValueError("unexpected native array capture metadata")
        values = list(struct.unpack_from("<256i", raw, cursor))
        cursor += got
        if any(value < 0 for value in values):
            raise ValueError("negative entry in captured count array")
        key = (start, record, field)
        if key in result:
            raise ValueError("duplicate native array capture")
        result[key] = values
    if cursor != len(raw):
        raise ValueError("trailing array capture bytes")
    return result


def series_summary(values: list[int]) -> dict[str, int | None]:
    peak = max(values)
    return {
        "nonzero_bins": sum(value != 0 for value in values),
        "total_entries": sum(values),
        "maximum": peak,
        "maximum_index": values.index(peak) if peak else None,
    }


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--capture-dir", type=Path, default=Path(__file__).resolve().parents[2] /
                        "analysis" / "native_live_record_r38" / "captures")
    parser.add_argument("--dll", type=Path, default=Path(__file__).resolve().parents[2] /
                        "Vibraimage_SDK" / "run" / "ViEngine.dll")
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if sha256(args.dll.read_bytes()) != DLL_SHA256:
        raise ValueError("pinned vendor DLL hash mismatch")

    base_raw = (args.capture_dir / "native_base.bin").read_bytes()
    address, ok, got = struct.unpack_from("<QQQ", base_raw, 0)
    if ok != 1 or got != 0x14000 or len(base_raw) != 24 + got:
        raise ValueError("unexpected native base memory capture")
    base = base_raw[24:]
    src_begin, src_end = struct.unpack_from("<QQ", base, 0x1068)
    pub_begin, pub_end = struct.unpack_from("<QQ", base, 0x1080)
    src_addr, src_limit, src_bytes = read_vector(args.capture_dir / "source_vector.bin")
    pub_addr, pub_limit, pub_bytes = read_vector(args.capture_dir / "published_vector.bin")
    if (src_addr, src_limit) != (src_begin, src_end) or (pub_addr, pub_limit) != (pub_begin, pub_end):
        raise ValueError("vector headers disagree with engine pointer fields")
    # The deep copy owns separate array storage, so raw pointer fields in the
    # record bytes differ.  Equality is required of the captured value arrays.

    arrays = read_arrays(args.capture_dir / "arrays.bin")
    expected_keys = {
        (vector, record, field)
        for vector in (src_addr, pub_addr)
        for record in ACTIVE_RECORDS
        for field in FIELDS
    }
    if set(arrays) != expected_keys:
        raise ValueError("captured active-record array inventory mismatch")
    for record in ACTIVE_RECORDS:
        for field in FIELDS:
            if arrays[(src_addr, record, field)] != arrays[(pub_addr, record, field)]:
                raise ValueError("source/public array differs")
            pointer, count = struct.unpack_from("<QQ", src_bytes, record * STRIDE + field)
            # Values are copied from the record table; the data pointer itself
            # is intentionally not part of the sanitized array file.
            if not pointer or count != 256:
                raise ValueError("record no longer names a 256-entry array")

    callback_raw = json.loads((args.capture_dir / "callback_raw.json").read_text(encoding="utf-8-sig"))
    callbacks = {item["id"]: item for item in callback_raw["histograms"]}
    identities = []
    for identifier, (record, field) in sorted(EXACT_IDENTITIES.items()):
        if identifier not in callbacks:
            raise ValueError(f"missing callback id {identifier}")
        exported = callbacks[identifier]["raw_values"]
        stored = arrays[(src_addr, record, field)]
        if len(exported) != 256 or exported != stored:
            raise ValueError(f"callback identity failed for id {identifier}")
        identities.append({
            "id": identifier,
            "record": record,
            "field": f"0x{field:x}",
            "exact_256_entries": True,
            **series_summary(stored),
        })

    # Diagnostic non-identities must remain explicit rather than being assigned
    # from neighboring offsets or the enum order.
    candidates = [
        {"record": record, "field": f"0x{field:x}",
         **series_summary(arrays[(src_addr, record, field)])}
        for record in ACTIVE_RECORDS for field in FIELDS
        if not any(record == r and field == f for r, f in
                   (EXACT_IDENTITIES.values()))
    ]
    report = {
        "schema": SCHEMA,
        "vendor_dll_sha256": DLL_SHA256,
        "capture": {
            "native_base_address": f"0x{address:x}", "native_base_read_bytes": got,
            "source_vector_address": f"0x{src_addr:x}", "published_vector_address": f"0x{pub_addr:x}",
            "record_stride": STRIDE, "records": RECORD_COUNT,
            "active_record_indices": list(ACTIVE_RECORDS),
            "source_published_records_equal": src_bytes == pub_bytes,
            "source_published_record_bytes_differing": sum(a != b for a, b in zip(src_bytes, pub_bytes)),
            "source_published_active_arrays_equal": True,
            "captured_arrays": len(arrays),
            "sha256": {name: sha256((args.capture_dir / name).read_bytes()) for name in
                       ("native_base.bin", "source_vector.bin", "published_vector.bin",
                        "arrays.bin", "callback_raw.json")},
        },
        "exact_callback_identities": identities,
        "unmatched_record_arrays": candidates,
        "unassigned_callback_ids": sorted(set(range(122, 143)) - set(EXACT_IDENTITIES)),
        "callback_129_raw_total": sum(callbacks[129]["raw_values"]) if 129 in callbacks else None,
        "scope": [
            "One live Windows capture at probe target frame 30; no vendor XML was read.",
            "Bit-exact identity covers the returned raw_values and 256 captured int32 entries.",
            "An exact per-frame callback is not evidence of report-window accumulation or XML serialization.",
            "No unmatched record array is assigned to an enum identifier by offset order.",
        ],
    }
    serialized = json.dumps(report, ensure_ascii=False, indent=2) + "\n"
    if args.output:
        args.output.write_text(serialized, encoding="utf-8")
    nb0 = next(item for item in identities if item["id"] == 123)
    fb0 = next(item for item in identities if item["id"] == 136)
    print(f"OK {SCHEMA} exact_ids={len(identities)} records=33 active=3 "
          f"active_arrays_equal=True NB0_sum={nb0['total_entries']} FB0_sum={fb0['total_entries']}")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (OSError, ValueError, KeyError, OverflowError) as error:
        print(f"ERROR {error}", file=sys.stderr)
        raise SystemExit(1)
