"""Freeze a V10 ProcDT call-boundary trace as a portable regression oracle.

Usage: extract_native_period_vectors.py OUT.tsv PROC_CALL_STREAM PROCDT_TRACE

The first input is a research-only journal captured around calls to the native
processor.  It supplies the actual scalar inputs, engine timestamps and state
after each call.  The second input is the final native processor object and
its two materialized 100-float rings.  The portable library consumes only the
resulting TSV bit patterns; it never loads the DLL or the journal.
"""
from pathlib import Path
import struct
import sys


def u32(data, offset):
    return struct.unpack_from("<I", data, offset)[0]


def hex32(value):
    return f"{value:08x}"


def f64_hex(value):
    return f"{struct.unpack('<Q', struct.pack('<d', value))[0]:016x}"


def main():
    if len(sys.argv) != 4:
        raise SystemExit("usage: extractor OUT.tsv PROC_CALL_STREAM PROCDT_TRACE")
    out, journal_path, trace_path = map(Path, sys.argv[1:])
    journal = journal_path.read_bytes()
    if len(journal) < 32 or journal[:16] != b"VIBRAPROCSTRMST1":
        raise SystemExit("unexpected ProcDT call journal header")
    count, record_size = struct.unpack_from("<QQ", journal, 16)
    if count != 50 or record_size != 624 or len(journal) != 32 + count * record_size:
        raise SystemExit("unexpected ProcDT call journal dimensions")

    trace = trace_path.read_bytes()
    if trace[:16] != b"VIBRAPROCDT1\r\n\x00\x00" or len(trace) != 3968:
        raise SystemExit("unexpected ProcDT trace header or size")
    obj = trace[16:16 + 0xc38]
    off = 16 + 0xc38
    if struct.unpack_from("<Q", trace, off)[0] != 100:
        raise SystemExit("unexpected native ring capacity")
    off += 8
    rings = []
    for _ in range(2):
        if struct.unpack_from("<Q", trace, off)[0] != 400:
            raise SystemExit("unexpected native ring byte length")
        off += 8
        rings.append(trace[off:off + 400])
        off += 400
    if off != len(trace):
        raise SystemExit("trailing data in ProcDT trace")

    records = [journal[32 + i * record_size:32 + (i + 1) * record_size]
               for i in range(count)]
    # The first invocation lazily loads the filter coefficients from the
    # configuration cache.  The final invocation has them materialized.
    final_after = records[-1][344:344 + 0x118]
    coeffs = [u32(final_after, 0x28 + o) for o in (0x14, 0x18, 0x1c, 0x24, 0x28)]
    proc_ids = [u32(obj, o) for o in (8, 0xc, 0x10, 0x14, 0x18, 0x1c, 0x20)]
    if proc_ids != [0xbf, 0xc1, 0xc0, 0x2b, 0x2c, 0x2d, 0xc2]:
        raise SystemExit("unexpected native processor output IDs")
    if obj[:0x118] != records[-1][344:344 + 0x118]:
        raise SystemExit("final trace object differs from final hooked call")
    if u32(obj, 0xd0) != 98 or u32(obj, 0xd8) != 98 or u32(obj, 0xdc) != 16:
        raise SystemExit("unexpected final shared-cursor state")
    occupied = [sum(u32(ring, 4 * i) != 0x7f7fffff for i in range(100))
                for ring in rings]
    if occupied != [8, 8]:
        raise SystemExit("unexpected final ring occupancy")

    published = []
    for i, rec in enumerate(records):
        proc, qpc = struct.unpack_from("<QQ", rec, 0)
        seq, tid, slot = struct.unpack_from("<IIi", rec, 24)
        result = struct.unpack_from("<i", rec, 40)[0]
        if seq != i or slot != 0 or proc != struct.unpack_from("<Q", records[0], 0)[0]:
            raise SystemExit("journal does not describe one ProcDT slot in order")
        if result not in (1, -255):
            raise SystemExit("unexpected native ProcDT result")
        before = rec[64:64 + 0x118]
        after = rec[344:344 + 0x118]
        if i and [u32(before, 0x28 + o) for o in (0x14, 0x18, 0x1c, 0x24, 0x28)] != coeffs:
            raise SystemExit("filter coefficients changed during captured stream")
        if [u32(after, 0x28 + o) for o in (0x14, 0x18, 0x1c, 0x24, 0x28)] != coeffs:
            raise SystemExit("filter coefficients changed by a call")
        if i and list(struct.unpack_from("<5f", before, 0x28 + 0x14)) != list(
                struct.unpack_from("<5f", after, 0x28 + 0x14)):
            raise SystemExit("filter coefficients differ before and after a call")
        if u32(after, 0x60) != u32(rec, 36) or u32(after, 0x54) != u32(after, 0x38):
            raise SystemExit("filter state does not contain the captured input/output")
        published.append(result == -255)
    if [i for i, flag in enumerate(published) if flag] != [4, 15, 20, 26, 28, 34, 38, 45]:
        raise SystemExit("unexpected crossing publication positions")

    rows = [
        "# V10 ProcDT real native call stream (research hook); binary32/binary64 hex bits",
        "# target native processor = CVIEngineProcDT at engine + 0x9e188, slot zero",
        "# Call zero is a warm-up. Native reset between zero and one retained filter history.",
        "# reported_f* are the native config values after that call; they persist between publications.",
        "coeffs\t" + "\t".join(hex32(v) for v in coeffs),
        "calls\t50",
        "\t".join(["call", "engine_time_bits", "input_bits", "x1", "x2", "y1", "y2",
                   "last_filtered", "previous_zero_bits", "previous_sample_bits",
                   "next_index", "total_writes", "shared_valid", "shared_sum",
                   "reported_f6", "reported_f7", "reported_f8", "reported_f9", "published"]),
    ]
    for i, rec in enumerate(records):
        after = rec[344:344 + 0x118]
        engine_time = struct.unpack_from("<d", rec, 16)[0]
        columns = [
            str(i), f64_hex(engine_time), hex32(u32(rec, 36)),
            *[hex32(u32(after, o)) for o in (0x60, 0x64, 0x54, 0x58, 0xb8)],
            f64_hex(struct.unpack_from("<d", after, 0xc0)[0]),
            f64_hex(struct.unpack_from("<d", after, 0xc8)[0]),
            *[str(u32(after, o)) for o in (0xd0, 0xd8, 0xdc)],
            hex32(u32(after, 0xd4)),
            *[hex32(u32(rec, o)) for o in (44, 48, 52, 56)],
            "1" if published[i] else "0",
        ]
        rows.append("\t".join(columns))
    rows.append("ring1\t" + "\t".join(hex32(u32(rings[0], 4 * i)) for i in range(100)))
    rows.append("ring2\t" + "\t".join(hex32(u32(rings[1], 4 * i)) for i in range(100)))
    out.write_text("\n".join(rows) + "\n", encoding="ascii", newline="\n")
    print(f"wrote {out} calls={count} publications={sum(published)} final_ring_valid={occupied}")


if __name__ == "__main__":
    main()
