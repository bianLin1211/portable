"""Freeze the CStatFFTW worker's input spectrum and native F5X/ratio outputs.

Usage: python extract_native_fft_vectors.py output.tsv snapshot.bin [...]

The snapshots are exploration captures from the vendor Windows engine. The
probe layout is engine[0x9ee18] | config[0x18000] | state[0x1000] |
work[0x100] | float spectrum[count]. Only the spectrum and two float state
fields are exported; addresses/ASLR pointers are deliberately omitted.
"""
from pathlib import Path
import struct
import sys


def load(path):
    data = Path(path).read_bytes()
    base = 0x9EE18
    state = base + 0x18000
    work = state + 0x1000
    spectrum = work + 0x100
    count = struct.unpack_from("<i", data, work)[0]
    if not 0 < count <= 65536 or len(data) != spectrum + 4 * count:
        raise ValueError(f"{path}: unexpected native snapshot layout")
    values = struct.unpack_from(f"<{count}I", data, spectrum)
    f5x_bits = struct.unpack_from("<I", data, state + 0xB4)[0]
    ratio_bits = struct.unpack_from("<I", data, state + 0xB8)[0]
    f5x, ratio = struct.unpack("<ff", struct.pack("<II", f5x_bits, ratio_bits))
    if not (0.0 < f5x <= 1.0 and 0.0 < ratio <= 1.0):
        raise ValueError(f"{path}: invalid native FFT ratio output")
    # Every participating value is finite. The native array's unused tail is
    # not part of this kernel and is not exported.
    for bits in values[: count // 2]:
        value = struct.unpack("<f", struct.pack("<I", bits))[0]
        if not (value == value and abs(value) < float("inf")):
            raise ValueError(f"{path}: non-finite participating spectrum value")
    return count, f5x_bits, ratio_bits, values


def main():
    if len(sys.argv) < 3:
        raise SystemExit(__doc__)
    rows = []
    for path in sys.argv[2:]:
        count, f5x_bits, ratio_bits, values = load(path)
        rows.append(
            f"{Path(path).stem}\t{count}\t{f5x_bits:08x}\t{ratio_bits:08x}\t"
            + "\t".join(f"{bits:08x}" for bits in values)
        )
    Path(sys.argv[1]).write_text(
        "sample\tn\texpected_f5x_bits\texpected_ratio_bits\tspectrum_f32_bits\n"
        + "\n".join(rows)
        + "\n",
        encoding="ascii",
    )
    print(f"wrote {len(rows)} native FFT ratio vectors to {sys.argv[1]}")


if __name__ == "__main__":
    main()
