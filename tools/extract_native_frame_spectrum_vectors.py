#!/usr/bin/env python3
"""Freeze native CStatFFTW traces as portable frame-to-spectrum gold vectors."""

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
    state, work, cosines, sines, real, imag, magnitudes, raw, spectrum = blobs
    count = struct.unpack_from("<i", work, 0)[0]
    rotation = struct.unpack_from("<q", state, 0x18)[0]
    f5x_bits = struct.unpack_from("<I", state, 0xb4)[0]
    ratio_bits = struct.unpack_from("<I", state, 0xb8)[0]
    if count != N:
        raise ValueError(f"{path}: expected 128-point FFT, got {count}")
    # Guard the trace against an upstream layout mix-up. Only the first 64
    # magnitudes are valid; the unused tail of `spectrum` is never exported.
    for offset, blob in ((0x60, real), (0x78, imag), (0x90, magnitudes)):
        begin = struct.unpack_from("<Q", state, offset)[0]
        end = struct.unpack_from("<Q", state, offset + 8)[0]
        if end - begin != len(blob):
            raise ValueError(f"{path}: vector size mismatch at state+{offset:#x}")
    raw_values = struct.unpack("<128f", raw)
    native_spectrum = struct.unpack_from("<64f", spectrum, 0)
    return {
        "rotation": rotation,
        "f5x_bits": f5x_bits,
        "ratio_bits": ratio_bits,
        "raw": raw_values,
        "spectrum": native_spectrum,
    }


def bits(value):
    return f"{struct.unpack('<I', struct.pack('<f', value))[0]:08x}"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("output", type=Path)
    parser.add_argument("traces", nargs="+", type=Path)
    args = parser.parse_args()
    lines = [
        "# native 128-float window -> normalized magnitude spectrum -> F5X/high-low ratio",
        "# columns: sample n rotation f5x_bits ratio_bits raw_128_f32_bits spectrum_64_f32_bits",
    ]
    for path in args.traces:
        row = read_trace(path)
        fields = [path.stem, str(N), str(row["rotation"]),
                  f'{row["f5x_bits"]:08x}', f'{row["ratio_bits"]:08x}']
        fields.extend(bits(v) for v in row["raw"])
        fields.extend(bits(v) for v in row["spectrum"])
        lines.append("\t".join(fields))
    args.output.write_text("\n".join(lines) + "\n", encoding="ascii")
    print(f"wrote {len(args.traces)} native traces to {args.output}")


if __name__ == "__main__":
    main()
