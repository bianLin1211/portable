#!/usr/bin/env python3
"""Recreate the four controlled, derived R11.1 media variants; stdlib only."""
from __future__ import annotations
import argparse
from pathlib import Path
import subprocess
import sys

RECIPES = (
    ("sxt_320x240_mpeg4_10fps.avi", "scale=320:240:flags=bicubic,fps=10", 32,
     ["-an", "-c:v", "mpeg4", "-q:v", "8"]),
    ("sxt_160x120_h264_25fps.mp4", "scale=160:120:flags=bicubic,fps=25", 50,
     ["-an", "-pix_fmt", "yuv420p", "-c:v", "libx264", "-profile:v", "baseline", "-preset", "fast", "-threads", "1"]),
    ("sxt_1280x720_mjpeg_15fps.avi", "scale=1280:720:flags=bicubic,fps=15", 16,
     ["-an", "-c:v", "mjpeg", "-q:v", "8"]),
    ("sxt_320x240_gray8_rawvideo_5fps.avi", "scale=320:240:flags=bicubic,fps=5", 8,
     ["-an", "-pix_fmt", "gray", "-c:v", "rawvideo"]),
)

def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--ffmpeg", type=Path, required=True)
    ap.add_argument("--source", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    a = ap.parse_args()
    if not a.ffmpeg.is_file() or not a.source.is_file():
        print("MEDIA_DERIVE_ERROR missing ffmpeg or source", file=sys.stderr)
        return 2
    if a.out.exists():
        print("MEDIA_DERIVE_ERROR output directory already exists", file=sys.stderr)
        return 2
    a.out.mkdir(parents=True)
    for name, vf, frames, codec in RECIPES:
        cmd = [str(a.ffmpeg), "-hide_banner", "-loglevel", "error", "-y", "-t", "5", "-i", str(a.source),
               "-map_metadata", "-1", "-fflags", "+bitexact", "-flags:v", "+bitexact", "-vf", vf,
               *codec, "-frames:v", str(frames), str(a.out / name)]
        try:
            result = subprocess.run(cmd, capture_output=True, timeout=120)
        except (OSError, subprocess.TimeoutExpired) as e:
            print(f"MEDIA_DERIVE_ERROR {name}: {e}", file=sys.stderr)
            return 2
        if result.returncode != 0 or result.stderr:
            print(f"MEDIA_DERIVE_ERROR {name} rc={result.returncode}", file=sys.stderr)
            return 2
        print(f"DERIVED {name} {a.out.joinpath(name).stat().st_size}")
    print(f"MEDIA_DERIVE_OK variants={len(RECIPES)} derived_only=true")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
