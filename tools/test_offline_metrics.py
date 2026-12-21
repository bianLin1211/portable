#!/usr/bin/env python3
"""Self-test for the offline BGR24 stdin -> TSV stdout integration driver.

This checks the transport, serialization and failure contracts only. Numerical
correctness of the underlying scalar stages remains covered by the C++ native
golden regressions. No external video decoder is required here.
"""

from __future__ import annotations

import argparse
import math
from pathlib import Path
import subprocess
import sys


def run(exe: Path, args: list[str], data: bytes = b"") -> subprocess.CompletedProcess[bytes]:
    return subprocess.run(
        [str(exe), *args], input=data, stdout=subprocess.PIPE,
        stderr=subprocess.PIPE, timeout=30, check=False,
    )


def check_stream(exe: Path, width: int, height: int, fps: float, count: int) -> None:
    args = ["--width", str(width), "--height", str(height), "--fps", format(fps, ".17g")]
    frame_bytes = width * height * 3
    frame = bytes((x * 3 + y * 5 + c * 7) & 255 for y in range(height) for x in range(width) for c in range(3))
    payload = b"".join(bytes((v + i * 13) & 255 for v in frame) for i in range(count))
    result = run(exe, args, payload)
    assert result.returncode == 0, result.stderr.decode("utf-8", "replace")
    assert b"\r" not in result.stdout
    lines = result.stdout.decode("ascii").splitlines()
    assert len(lines) == count + 1
    header = lines[0].split("\t")
    assert len(header) == 24
    assert header[:3] == ["frame", "time_s", "sum_current"]
    assert header[-4:] == ["f6", "f7", "f8", "f9"]
    rows = [dict(zip(header, line.split("\t"))) for line in lines[1:]]
    assert all(len(r) == 24 and None not in r for r in rows)
    assert f"frames={count} width={width} height={height} fps=" in result.stderr.decode("ascii")
    for i, row in enumerate(rows):
        assert int(row["frame"]) == i
        assert float(row["time_s"]) == (i + 1) / fps
        assert int(row["f1x_history_releases"]) == i
        assert int(row["spectrum_ready"]) == int(i >= 1)
        assert int(row["period_published"]) in (0, 1)
        for name in ("sum_current", "sum_respond", "sum_alive", "sum_central", "sum_peripheral",
                     "f1x_ratio", "f1x_delta", "mean_current", "mean_respond"):
            assert math.isfinite(float(row[name])), (i, name)
        for name in ("central_vectors", "peripheral_vectors", "respond_lanes", "evaluated_lanes"):
            assert 0 <= int(row[name]) <= 0xFFFFFFFF, (i, name)
        for name in ("f5x", "high_to_low_ratio"):
            value = float(row[name])
            assert (i >= 1 and math.isfinite(value)) or (i == 0 and math.isnan(value)), (i, name)
        for name in ("f6", "f7", "f8", "f9"):
            value = float(row[name])
            assert math.isfinite(value) if row["period_published"] == "1" else math.isnan(value), (i, name)
    assert frame_bytes * count == len(payload)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--exe", type=Path, default=None)
    args = parser.parse_args()
    repo = Path(__file__).resolve().parents[2]
    default = repo / "portable" / "build" / ("vibra_offline_metrics.exe" if sys.platform == "win32" else "vibra_offline_metrics")
    exe = (args.exe or default).resolve()
    if not exe.is_file():
        print(f"driver not found: {exe}", file=sys.stderr)
        return 2
    width, height, fps, count = 16, 6, 30.0, 260
    check_stream(exe, width, height, fps, count)
    args = ["--width", str(width), "--height", str(height), "--fps", format(fps, ".17g")]
    frame_bytes = width * height * 3
    # Complete frames followed by an incomplete tail must not be reported as
    # a successful stream, even though earlier rows may already be emitted.
    partial = run(exe, args, bytes(frame_bytes + 7))
    assert partial.returncode == 3
    assert b"truncated input frame at index 1" in partial.stderr
    empty = run(exe, args, b"")
    assert empty.returncode == 0
    assert len(empty.stdout.splitlines()) == 1
    assert b"frames=0" in empty.stderr
    # Invalid geometry is rejected by the analyzer constructor.
    assert run(exe, ["--width", "7", "--height", "6", "--fps", "30"]).returncode == 2
    for malformed in (["--width", "16", "--height", "6"],
                      ["--width", "16", "--height", "6", "--fps", "nan"],
                      ["--width", "16", "--height", "6", "--fps", "-30"],
                      ["--width", "16", "--height", "6", "--fps", "30", "--bogus"]):
        assert run(exe, malformed).returncode == 2
    print(f"PASS offline_driver frames={count} width={width} height={height} fps={fps:g} "
          "columns=24 serialized_rows=260 empty_stream=true truncated_tail_rejected=true invalid_cli_rejected=true")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
