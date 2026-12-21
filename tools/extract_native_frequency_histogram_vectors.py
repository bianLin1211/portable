#!/usr/bin/env python3
"""Freeze native CStatFFTW resampling outputs from saved V10 worker traces."""

from pathlib import Path
import argparse
import struct

MAGIC = b"VIBRAFFTTRACE1\r\n"
N = 128
SIZES = (0x1000, 0x898, 512, 512, 1024, 1024, 512, 512, 512)


def read_trace(path):
    data = path.read_bytes()
    if data[:16] != MAGIC:
        raise ValueError(f"{path}: bad trace magic")
    pos = 16
    blobs = []
    for size in SIZES:
        length = struct.unpack_from("<Q", data, pos)[0]
        pos += 8
        if length != size or pos + length > len(data):
            raise ValueError(f"{path}: unexpected blob length or truncated trace")
        blobs.append(data[pos:pos + length])
        pos += length
    if pos != len(data):
        raise ValueError(f"{path}: trailing bytes")
    state, work = blobs[0], blobs[1]
    count, mode = struct.unpack_from("<ii", work, 0)
    if count != N or mode != 0:
        raise ValueError(f"{path}: expected n=128 and observed work[1]=0 branch")
    rotation = struct.unpack_from("<q", state, 0x18)[0]
    raw = struct.unpack_from("<128f", blobs[7], 0)
    normalized = struct.unpack_from("<256f", work, 0x98)
    scaled = struct.unpack_from("<256i", work, 0x498)
    return rotation, raw, normalized, scaled


def float_bits(value):
    return f"{struct.unpack('<I', struct.pack('<f', value))[0]:08x}"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("output", type=Path)
    parser.add_argument("traces", nargs="+", type=Path)
    args = parser.parse_args()
    lines = [
        "# native work[0]=128/work[1]=0 branch: raw window -> float[256] histogram and int32[256] permille view",
        "# columns: sample rotation raw_128_f32_bits histogram_256_f32_bits scaled_256_i32",
    ]
    for index, path in enumerate(args.traces, 1):
        rotation, raw, normalized, scaled = read_trace(path)
        fields = [f"native_frequency_{index}", str(rotation)]
        fields.extend(float_bits(value) for value in raw)
        fields.extend(float_bits(value) for value in normalized)
        fields.extend(str(value) for value in scaled)
        lines.append("\t".join(fields))
    args.output.write_text("\n".join(lines) + "\n", encoding="ascii")
    print(f"wrote {len(args.traces)} native frequency-histogram traces to {args.output}")


if __name__ == "__main__":
    main()
