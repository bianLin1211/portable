#!/usr/bin/env python3
"""Validate direct native mono8-to-triplets captures and freeze their table."""

import hashlib
import sys
from pathlib import Path


def main() -> int:
    if len(sys.argv) != 3:
        print("usage: extract_native_triplet_vectors.py RAW.tsv FROZEN.tsv", file=sys.stderr)
        return 64
    source, destination = map(Path, sys.argv[1:])
    lines = source.read_bytes().splitlines()
    if len(lines) < 2 or lines[0] != b"case\tcount\tinput_mono8_hex\toutput_bgr24_hex":
        raise ValueError("unexpected header")
    canonical = [lines[0]]
    seen = set()
    covered = set()
    total_count = 0
    total_output = 0
    for line in lines[1:]:
        fields = line.split(b"\t")
        if len(fields) != 4:
            raise ValueError("row does not have four fields")
        try:
            name = fields[0].decode("ascii")
            count_text = fields[1].decode("ascii")
        except UnicodeDecodeError as exc:
            raise ValueError("non-ASCII name or count") from exc
        if not name or name in seen or not count_text.isdigit():
            raise ValueError("bad or duplicate name/count")
        if count_text != str(int(count_text)):
            raise ValueError("non-canonical count")
        count = int(count_text)
        seen.add(name)
        encoded_input, encoded_output = fields[2], fields[3]
        if (len(encoded_input) != count * 2 or len(encoded_output) != count * 6
                or encoded_input != encoded_input.lower()
                or encoded_output != encoded_output.lower()):
            raise ValueError("hex length or lowercase convention mismatch")
        sample = bytes.fromhex(encoded_input.decode("ascii"))
        captured = bytes.fromhex(encoded_output.decode("ascii"))
        if any(captured[i * 3 + lane] != sample[i]
               for i in range(count) for lane in range(3)):
            raise ValueError(f"captured output is not triplet replication: {name}")
        covered.update(sample)
        total_count += count
        total_output += len(captured)
        canonical.append(line)
    data = b"\n".join(canonical) + b"\n"
    destination.write_bytes(data)
    print(f"rows={len(seen)} source_bytes={total_count} output_bytes={total_output} "
          f"distinct_input_values={len(covered)} formula_mismatches=0 "
          f"raw_sha256={hashlib.sha256(source.read_bytes()).hexdigest()} "
          f"frozen_sha256={hashlib.sha256(data).hexdigest()}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
