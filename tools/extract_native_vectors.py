"""Freeze the native histogram results into an exact, dependency-free test set."""

import argparse
import json
import struct
from pathlib import Path


def float_bits(value: float) -> str:
    return f"{struct.unpack('<I', struct.pack('<f', value))[0]:08x}"


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("baseline", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    baseline = json.loads(args.baseline.read_text(encoding="utf-8"))
    vectors = 0
    with args.output.open("w", encoding="ascii", newline="\n") as stream:
        stream.write("id\traw[0..255]\texpected_float32_bits[0..255]\n")
        for item in baseline["histograms"]:
            raw = item["raw_values"]
            expected = item["values"]
            # Other histogram families can have integer storage but no
            # normalized-float view. They are not vectors for this component.
            if len(raw) != 256 or len(expected) != 256 or max(raw, default=0) <= 0:
                continue
            if not any(value != 0.0 for value in expected):
                continue
            cells = [str(item["id"]), *(str(value) for value in raw), *(float_bits(value) for value in expected)]
            stream.write("\t".join(cells) + "\n")
            vectors += 1
    print(f"wrote {vectors} native vectors to {args.output}")


if __name__ == "__main__":
    main()
