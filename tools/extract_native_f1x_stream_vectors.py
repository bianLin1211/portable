#!/usr/bin/env python3
"""Freeze the four published native F1X statistics used by the stream test.

These are the native engine's published values for the 30-frame 640x480
benchmark session, not values produced by the portable implementation.
Input BGR frames are copied separately and sha256-listed beside the fixtures.
"""

import argparse
import json
import struct
from pathlib import Path


def float32_bits(value: float) -> str:
    return f"{struct.unpack('<I', struct.pack('<f', value))[0]:08X}"


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("native_baseline", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()

    data = json.loads(args.native_baseline.read_text(encoding="utf-8"))
    if data["target_frame"] != 30 or data["valid_histograms"] != 150:
        raise ValueError("unexpected native baseline session")
    by_id = {item["id"]: item for item in data["results"]}
    expected = {
        "final_mean_current_bits": float32_bits(by_id[176]["f1"]),
        "final_mean_respond_bits": float32_bits(by_id[177]["f1"]),
        "final_f1x_bits": float32_bits(by_id[183]["f1"]),
        "final_f1d_bits": float32_bits(by_id[184]["f1"]),
    }
    if expected != {
        "final_mean_current_bits": "42DC2A52",
        "final_mean_respond_bits": "3D3A4F6B",
        "final_f1x_bits": "3BE13CAA",
        "final_f1d_bits": "3B420B2E",
    }:
        raise ValueError(f"unexpected native published values: {expected}")

    rows = [
        ("target_frame", "30"),
        ("width", "640"),
        ("height", "480"),
        ("sequence_frames", "30"),
        *sorted(expected.items()),
    ]
    args.output.write_text(
        "key\tvalue\n" + "".join(f"{key}\t{value}\n" for key, value in rows),
        encoding="ascii",
        newline="\n",
    )
    print(f"wrote {args.output}: {len(rows)} entries from native session")


if __name__ == "__main__":
    main()
