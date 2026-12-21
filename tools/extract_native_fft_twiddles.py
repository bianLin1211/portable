#!/usr/bin/env python3
"""Freeze the binary64 cosine/sine tables stored by native CStatFFTW traces."""

from pathlib import Path
import argparse
import struct

N = 128
HALF = N // 2
MAGIC = b"VIBRAFFTTRACE1\r\n"
SIZES = (0x1000, 0x898, 512, 512, 1024, 1024, 512, 512, 512)


def read_twiddles(path):
    data = path.read_bytes()
    if data[:16] != MAGIC:
        raise ValueError(f"{path}: bad trace magic")
    pos = 16
    blobs = []
    for size in SIZES:
        if pos + 8 > len(data):
            raise ValueError(f"{path}: truncated trace")
        length = struct.unpack_from("<Q", data, pos)[0]
        pos += 8
        if length != size or pos + length > len(data):
            raise ValueError(f"{path}: unexpected blob length or truncated trace")
        blobs.append(data[pos:pos + length])
        pos += length
    if pos != len(data):
        raise ValueError(f"{path}: trailing bytes")
    # The native fixed-size trace reserves 64 binary64 coefficients per table.
    cosine = struct.unpack("<64Q", blobs[2])
    sine = struct.unpack("<64Q", blobs[3])
    return cosine, sine


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("output", type=Path)
    parser.add_argument("traces", nargs="+", type=Path)
    args = parser.parse_args()
    reference = read_twiddles(args.traces[0])
    for path in args.traces[1:]:
        if read_twiddles(path) != reference:
            raise ValueError(f"{path}: coefficient tables differ from {args.traces[0]}")
    lines = [
        "# native CStatFFTW 128-point binary64 cosine/sine tables; all source traces equal",
        "# columns: index cosine_bits16 sine_bits16",
    ]
    for index, (cosine_bits, sine_bits) in enumerate(zip(*reference)):
        lines.append(f"{index}\t{cosine_bits:016x}\t{sine_bits:016x}")
    args.output.write_text("\n".join(lines) + "\n", encoding="ascii")
    print(f"wrote {len(lines) - 2} coefficient pairs from {len(args.traces)} traces to {args.output}")


if __name__ == "__main__":
    main()
