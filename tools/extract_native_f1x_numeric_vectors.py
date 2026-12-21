"""Freeze Windows DLL observations for two adjacent numeric kernels.

Usage: extract_native_f1x_numeric_vectors.py RAW_TSV OUTPUT_TSV

The raw seven-column TSV is produced by unified/explore/ViUpstreamNumericOracle.
All byte strings are kept in native little-endian order.  This script is an
evidence normalizer only; it is not used by the portable library or its tests.
"""
import struct
import sys
from pathlib import Path

EXPECTED = {
    "round_0": ("round", 0),
    "round_1": ("round", 16),
    "round_2": ("round", 24),
    "round_3": ("round", 64),
    "round_4": ("round", 64),
    "round_5": ("round", 64),
    "hist_empty": ("hist", 0),
    "hist_basic": ("hist", 12),
    "hist_accumulate_wrap": ("hist", 13),
    "hist_exhaustive_nonnegative_i16": ("hist", 32768),
}


def hex_field(text, size):
    if len(text) != 2 * size or text != text.lower() or text.strip() != text:
        raise ValueError("invalid hexadecimal field length or case")
    return bytes.fromhex(text)


def main():
    if len(sys.argv) != 3:
        raise SystemExit("usage: extract_native_f1x_numeric_vectors.py RAW OUTPUT")
    raw_path, output_path = map(Path, sys.argv[1:])
    rows = []
    seen = set()
    for line_no, line in enumerate(raw_path.read_text(encoding="ascii").splitlines(), 1):
        fields = line.split("\t")
        if len(fields) != 7:
            raise ValueError(f"line {line_no}: expected seven fields")
        case, op, initial_hex, input_hex, output_hex, guard_hex, kind = fields
        if case not in EXPECTED or case in seen:
            raise ValueError(f"line {line_no}: unexpected or duplicate case")
        seen.add(case)
        want_op, count = EXPECTED[case]
        if op != want_op or kind != op:
            raise ValueError(f"line {line_no}: operation mismatch")
        inputs = hex_field(input_hex, count * (4 if op == "round" else 2))
        outputs = hex_field(output_hex, count * 4 if op == "round" else 1024)
        guard = hex_field(guard_hex, 32)
        if op == "round":
            if initial_hex != "-":
                raise ValueError(f"{case}: round must not have initial state")
            if guard != struct.pack("<I", 0xA5A5A55A) * 8:
                raise ValueError(f"{case}: guard changed")
            initial = "-"
        else:
            initial = initial_hex
            initial_bytes = hex_field(initial, 1024)
            if guard != struct.pack("<I", 0xDEADBEEF) * 8:
                raise ValueError(f"{case}: guard changed")
            a = list(struct.unpack("<256I", initial_bytes))
            for s in struct.unpack(f"<{count}h", inputs):
                if s < 0:
                    raise ValueError(f"{case}: negative sample is outside contract")
                a[min(s, 255)] = (a[min(s, 255)] + 1) & 0xffffffff
            if struct.pack("<256I", *a) != outputs:
                raise ValueError(f"{case}: native output is not additive clamped histogram")
        rows.append("\t".join((case, op, str(count), input_hex, initial, output_hex)))
    if seen != set(EXPECTED):
        raise ValueError("missing native cases")
    header = "case\toperation\tcount\tinput_hex\tinitial_hex\toutput_hex\n"
    output_path.write_bytes((header + "\n".join(rows) + "\n").encode("ascii"))
    print(f"wrote {output_path}: rows={len(rows)} native_round_calls=6 native_hist_calls=4")


if __name__ == "__main__":
    main()
