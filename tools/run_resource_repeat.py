"""Repeat the Windows resource probe as independent processes and audit each trace.

Standard library only.  This is bounded process-lifecycle sampling, not a
long-lived soak test, allocator tracker, or data-race detector.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import subprocess
import sys
import time
from pathlib import Path

CONDITIONS = ((640, 480, 512), (160, 120, 1024))
KEYS = ("live_blocks_delta", "peak_outstanding_blocks_delta", "allocation_calls",
        "release_calls", "requested_bytes")


def audit(raw: bytes, width: int, height: int, frames: int) -> dict[str, str]:
    if raw.startswith((b"\xff\xfe", b"\xfe\xff")):
        raise ValueError("UTF-16 trace")
    lines = raw.decode("utf-8").splitlines()
    if any(not line.isascii() for line in lines):
        raise ValueError("non-ASCII trace")
    geometry = f"{width}x{height}"
    rows = [dict(part.split("=", 1) for part in line.split()[1:])
            for line in lines if line.startswith("R14_RESOURCE geometry=")]
    resets = [line for line in lines if line.startswith("R14_RESOURCE_RESET ")]
    if len(rows) != 8 or len(resets) != 2 or sum(
            line.startswith("R14_RESOURCE_OK ") for line in lines) != 1:
        raise ValueError("row count or terminal markers")
    if [r["point"] for r in rows[:4]] != ["after_construct", "after_frames", "after_reset", "after_destroy"]:
        raise ValueError("default point order")
    if [r["point"] for r in rows[4:]] != ["after_construct", "after_frames", "after_reset", "after_destroy"]:
        raise ValueError("timed point order")
    if any(r["geometry"] != geometry or r["frames"] != str(frames) for r in rows):
        raise ValueError("geometry or frame count")
    if rows[0]["scenario"] != "default_stream" or rows[4]["scenario"] != "timed_default_stream":
        raise ValueError("scenario order")
    for a, b in zip(rows[:4], rows[4:]):
        if any(a[key] != b[key] for key in KEYS):
            raise ValueError("default/timed counters differ")
    handles = {r["handles"] for r in rows}
    threads = {r["threads"] for r in rows}
    if len(handles) != 1 or len(threads) != 1:
        raise ValueError("handle/thread samples vary")
    if any(rows[i]["live_blocks_delta"] != "0" for i in (3, 7)):
        raise ValueError("returned live blocks")
    if any("retained_live_blocks=0" not in line or "frame_count_zero=1" not in line for line in resets):
        raise ValueError("reset observation")
    if not lines[-1].startswith("R14_RESOURCE_OK ") or "returned_live_blocks_delta=0 " not in lines[-1] or not lines[-1].endswith("handles_delta=0 threads_delta=0"):
        raise ValueError("terminal contract")
    return {"handles": int(next(iter(handles))), "threads": int(next(iter(threads))),
            "accepted_stream_frames": 2 * frames,
            "allocations": int(rows[7]["allocation_calls"]) * 2,
            "releases": int(rows[7]["release_calls"]) * 2}


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--exe", required=True, type=Path)
    parser.add_argument("--iterations", type=int, default=100)
    parser.add_argument("--timeout", type=float, default=30.0)
    parser.add_argument("--report", required=True, type=Path)
    args = parser.parse_args()
    if not 1 <= args.iterations <= 10000 or not 0 < args.timeout <= 3600:
        return 2
    exe = args.exe.resolve()
    if not exe.is_file():
        print("RESOURCE_REPEAT_ERROR missing executable", file=sys.stderr)
        return 2
    started = time.perf_counter()
    totals = {g: {"executions": 0, "accepted_stream_frames": 0, "allocations": 0, "releases": 0}
              for g in CONDITIONS}
    for i in range(args.iterations):
        for width, height, frames in CONDITIONS:
            try:
                p = subprocess.run([str(exe), str(width), str(height), str(frames)],
                                   capture_output=True, timeout=args.timeout, check=False)
                if p.returncode != 0 or p.stderr:
                    raise ValueError(f"rc={p.returncode} stderr_bytes={len(p.stderr)}")
                values = audit(p.stdout, width, height, frames)
            except (OSError, subprocess.TimeoutExpired, UnicodeDecodeError, ValueError, KeyError) as exc:
                print(f"RESOURCE_REPEAT_ERROR iteration={i} geometry={width}x{height} {type(exc).__name__}: {exc}", file=sys.stderr)
                return 1
            total = totals[(width, height, frames)]
            total["executions"] += 1
            for key in ("accepted_stream_frames", "allocations", "releases"):
                total[key] += values[key]
    elapsed = time.perf_counter() - started
    report = {"schema": "vibra-portable.resource-repeat.v1", "status": "passed",
              "tool_sha256": hashlib.sha256(exe.read_bytes()).hexdigest(),
              "iterations_per_geometry": args.iterations, "timeout_seconds": args.timeout,
              "elapsed_seconds": round(elapsed, 3),
              "process_executions": args.iterations * len(CONDITIONS),
              "scope": "independent_windows_processes_default_and_timed_static_probe_only",
              "conditions": [{"geometry": f"{w}x{h}", "frames_per_stream": f, **totals[(w, h, f)]}
                             for w, h, f in CONDITIONS]}
    args.report.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf-8", newline="\n")
    print("RESOURCE_REPEAT_OK iterations={} processes={} accepted_stream_frames={} failures=0 elapsed_s={:.3f}".format(
        args.iterations, report["process_executions"],
        sum(x["accepted_stream_frames"] for x in report["conditions"]), elapsed))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
