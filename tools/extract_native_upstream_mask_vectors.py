"""Validate a raw Windows DLL mask capture and freeze its exact byte columns."""

import hashlib
import sys
from pathlib import Path

HEADER = "routine\tcount\tinput_hex\tmask_hex\tinitial_hex\toutput_hex"
BGR_COUNTS = {0, 1, 2, 3, 7, 8, 15, 16, 17, 31, 32, 33, 47, 48, 49, 63,
              64, 65, 127, 128, 129, 255, 256, 257}
BLOCK_COUNTS = {0, 1, 7, 15, 32, 33, 47, 64, 65, 79, 96, 97, 111, 128,
                129, 143, 256, 257, 307200}


def main():
    if len(sys.argv) != 3:
        raise SystemExit("usage: extract_native_upstream_mask_vectors.py RAW_TSV OUTPUT_TSV")
    raw = Path(sys.argv[1]).read_text(encoding="ascii").splitlines()
    if raw[0] != HEADER:
        raise SystemExit("unexpected header")
    seen = {"bgr24_mask": set(), "mono8_blocks32": set()}
    rows = []
    for number, line in enumerate(raw[1:], 2):
        fields = line.split("\t")
        if len(fields) != 6:
            raise SystemExit(f"{number}: expected six fields")
        routine, count_text, source_hex, mask_hex, initial_hex, output_hex = fields
        if routine not in seen:
            raise SystemExit(f"{number}: unknown routine")
        count = int(count_text)
        if count in seen[routine]:
            raise SystemExit(f"{number}: duplicate count")
        seen[routine].add(count)
        if routine == "bgr24_mask":
            if len(source_hex) != 6 * count or len(mask_hex) != 2 * count or initial_hex:
                raise SystemExit(f"{number}: invalid bgr field length")
        else:
            if len(source_hex) != 2 * count or len(mask_hex) != 2 * count:
                raise SystemExit(f"{number}: invalid mono field length")
            if initial_hex != "a5" * count:
                raise SystemExit(f"{number}: unexpected initial destination")
        if len(output_hex) != 2 * count:
            raise SystemExit(f"{number}: invalid output length")
        source = bytes.fromhex(source_hex)
        mask = bytes.fromhex(mask_hex)
        output = bytes.fromhex(output_hex)
        if routine == "bgr24_mask":
            expected = bytearray(count)
            for i in range(count):
                b, g, r = source[3 * i:3 * i + 3]
                mono = max(g, max(b, r) // 2)
                expected[i] = mono & mask[i]
        else:
            if count & 16:
                raise SystemExit(f"{number}: unsafe AVX block count")
            prefix = count & ~31
            expected = bytearray(count)
            for i in range(count):
                expected[i] = (source[i] & mask[i]) if i < prefix else 0xa5
        if output != expected:
            raise SystemExit(f"{number}: native output differs from bytewise semantics")
        rows.append("\t".join(fields))
    if seen["bgr24_mask"] != BGR_COUNTS or seen["mono8_blocks32"] != BLOCK_COUNTS:
        raise SystemExit("capture counts differ from required matrix")
    payload = (HEADER + "\n" + "\n".join(rows) + "\n").encode("ascii")
    out = Path(sys.argv[2])
    out.write_bytes(payload)
    print(f"wrote {out}: rows={len(rows)} bytes={len(payload)} sha256={hashlib.sha256(payload).hexdigest()}")


if __name__ == "__main__":
    main()
