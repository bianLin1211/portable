#!/usr/bin/env python3
"""Freeze the deterministic scalar cells of the six captured native Aura views.

The four words at byte offsets 32..47 are excluded: they contain native
process-specific addresses/state, not portable scalar row data. This tool only
extracts captured bytes; it does not infer the meaning or generation rules of
the cells.
"""

from pathlib import Path
import hashlib
import struct
import sys


HEADER = (
    "# Captured Windows x64 Aura row cells; offsets 32..47 intentionally omitted.\n"
    "view\trow\tint00\tint04\tint08\tint12\tint16\tint20\tint24\tint28\t"
    "float48_bits\tfloat52_bits\tint56\tint60\tint64\tint68\t"
    "color_left\tcolor_right\tfloat80_bits\tfloat84_bits\t"
    "int88\tint92\twidth_left\twidth_right\n"
)


def main() -> int:
    if len(sys.argv) != 3:
        print("usage: extract_native_aura_row_scalars.py INPUT_DIR OUTPUT_TSV", file=sys.stderr)
        return 2
    source = Path(sys.argv[1])
    output = Path(sys.argv[2])
    sums = {}
    for item in (source / "SHA256SUMS.txt").read_text(encoding="ascii").splitlines():
        if not item.strip():
            continue
        digest, name = item.split(maxsplit=1)
        sums[name] = digest
    lines = [HEADER.rstrip("\n")]
    rows = 0
    for n in range(3):
        for mode in range(2):
            name = f"aura_rows_n{n}_m{mode}.bin"
            data = (source / name).read_bytes()
            if len(data) != 480 * 104 or hashlib.sha256(data).hexdigest() != sums[name]:
                raise ValueError(f"capture identity mismatch: {name}")
            view = f"n{n}_m{mode}"
            for y in range(480):
                rec = data[y * 104:(y + 1) * 104]
                ints = [struct.unpack_from("<i", rec, off)[0] for off in (
                    0, 4, 8, 12, 16, 20, 24, 28, 56, 60, 64, 68, 72, 76,
                    88, 92, 96, 100)]
                fields = [str(v) for v in ints[:8]]
                fields.extend(f"{struct.unpack_from('<I', rec, off)[0]:08X}" for off in (48, 52))
                fields.extend(str(v) for v in ints[8:14])
                fields.extend(f"{struct.unpack_from('<I', rec, off)[0]:08X}" for off in (80, 84))
                fields.extend(str(v) for v in ints[14:])
                lines.append("\t".join([view, str(y), *fields]))
                rows += 1
    output.write_bytes(("\n".join(lines) + "\n").encode("ascii"))
    print(f"wrote {output}: rows={rows} scalar_fields={rows * 22} omitted_pointer_words=4")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
