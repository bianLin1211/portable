#!/usr/bin/env python3
"""Freeze the two native SetCallbackOnImg8 regression oracles.

The inputs are captures made by unified/explore/ViImageProbe.exe on Windows.
This script only slices already-captured bytes; it does not run the SDK.
"""
from __future__ import annotations

import argparse
from hashlib import sha256
from pathlib import Path

WIDTH, HEIGHT, FRAMES = 640, 480, 61
MONO_BYTES = WIDTH * HEIGHT
BGR_BYTES = MONO_BYTES * 3


def digest(data: bytes) -> str:
    return sha256(data).hexdigest()


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("gray_run", type=Path, help="61-frame BGR=G=R native run")
    parser.add_argument("color_run", type=Path, help="61-frame coloured native run")
    parser.add_argument("color_frame", type=Path, help="coloured input c01.bgr")
    parser.add_argument("output_dir", type=Path)
    args = parser.parse_args()

    gray_all = args.gray_run.read_bytes()
    color_all = args.color_run.read_bytes()
    if len(gray_all) != FRAMES * MONO_BYTES or len(color_all) != FRAMES * MONO_BYTES:
        raise SystemExit("native mono8 capture must contain 61 tightly packed 640x480 frames")

    # Session A: callback index 59 (t=5.9s) consumes input f2.900.bgr (index 29).
    gray = gray_all[59 * MONO_BYTES:60 * MONO_BYTES]
    gray_input = (args.output_dir / "input_f2_900.bgr").read_bytes()
    if len(gray_input) != BGR_BYTES:
        raise SystemExit("grayscale input must be 640x480 BGR24")
    for i, mono in enumerate(gray):
        b, g, r = gray_input[3 * i:3 * i + 3]
        if not (b == g == r == mono):
            raise SystemExit(f"grayscale identity failed at pixel {i}")

    # Session B: callback index 1 (t=0.1s) consumes coloured input c01.bgr (index 1).
    color = color_all[1 * MONO_BYTES:2 * MONO_BYTES]
    color_input = args.color_frame.read_bytes()
    if len(color_input) != BGR_BYTES:
        raise SystemExit("colour input must be 640x480 BGR24")
    if all(color_input[3 * i] == color_input[3 * i + 1] == color_input[3 * i + 2]
           for i in range(MONO_BYTES)):
        raise SystemExit("colour input unexpectedly has only grayscale pixels")
    for i, mono in enumerate(color):
        b, g, r = color_input[3 * i:3 * i + 3]
        if mono != max(g, max(b, r) // 2):
            raise SystemExit(f"native formula failed at pixel {i}")

    vectors = {
        "native_mono8_gray.bgr": gray,
        "native_mono8_color.bgr": color,
        "input_color_f1.bgr": color_input,
    }
    for name, data in vectors.items():
        (args.output_dir / name).write_bytes(data)
        print(f"{digest(data)}  {name}")


if __name__ == "__main__":
    main()
