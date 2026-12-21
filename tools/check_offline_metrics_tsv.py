#!/usr/bin/env python3
"""Validate the portable offline-video TSV contract without importing the C++ core."""

from __future__ import annotations

import argparse
import csv
import hashlib
import math
from pathlib import Path
import sys


COLUMNS = (
    "frame", "time_s", "sum_current", "sum_respond", "sum_alive", "sum_central",
    "sum_peripheral", "central_vectors", "peripheral_vectors", "respond_lanes",
    "evaluated_lanes", "f1x_ratio", "f1x_delta", "mean_current", "mean_respond",
    "f1x_history_releases", "spectrum_ready", "f5x", "high_to_low_ratio",
    "period_published", "f6", "f7", "f8", "f9",
)
COUNTS = (
    "frame", "central_vectors", "peripheral_vectors", "respond_lanes",
    "evaluated_lanes", "f1x_history_releases", "spectrum_ready", "period_published",
)
FINITE_FLOATS = (
    "time_s", "sum_current", "sum_respond", "sum_alive", "sum_central",
    "sum_peripheral", "f1x_ratio", "f1x_delta", "mean_current", "mean_respond",
)


class ContractError(ValueError):
    pass


def check(path: Path, fps: float | None, engine_offset: float = 0.0) -> tuple[int, int, int]:
    rows = 0
    ready = 0
    published = 0
    raw = path.read_bytes()
    text = raw.decode("utf-8", errors="strict")
    reader = csv.reader(text.splitlines(), delimiter="\t", quoting=csv.QUOTE_NONE, strict=True)
    header = next(reader, None)
    if header != list(COLUMNS):
        raise ContractError(f"{path}: header differs from the 24-column contract")
    for line, values in enumerate(reader, 2):
        where = f"{path}:{line}"
        if len(values) != len(COLUMNS):
            raise ContractError(f"{where}: expected 24 fields, got {len(values)}")
        row = dict(zip(COLUMNS, values))
        try:
            counts = {name: int(row[name]) for name in COUNTS}
            floats = {name: float(row[name]) for name in FINITE_FLOATS}
            optional = {name: float(row[name]) for name in ("f5x", "high_to_low_ratio", "f6", "f7", "f8", "f9")}
        except ValueError as exc:
            raise ContractError(f"{where}: non-numeric field: {exc}") from None
        if counts["frame"] != rows:
            raise ContractError(f"{where}: frame index is not contiguous from zero")
        if any(counts[name] < 0 for name in COUNTS):
            raise ContractError(f"{where}: a count field is negative")
        if counts["f1x_history_releases"] != rows:
            raise ContractError(f"{where}: f1x_history_releases differs from frame index")
        if counts["spectrum_ready"] != int(rows > 0):
            raise ContractError(f"{where}: spectrum_ready differs from warm-up contract")
        if counts["period_published"] not in (0, 1):
            raise ContractError(f"{where}: period_published is not 0 or 1")
        if any(not math.isfinite(value) for value in floats.values()):
            raise ContractError(f"{where}: required scalar is not finite")
        if fps is not None and not math.isclose(
            floats["time_s"], engine_offset + (rows + 1) / fps,
            rel_tol=1e-12, abs_tol=1e-15
        ):
            raise ContractError(
                f"{where}: time_s differs from engine_offset + (frame + 1) / fps"
            )
        for name in ("f5x", "high_to_low_ratio"):
            if not (math.isfinite(optional[name]) if rows > 0 else math.isnan(optional[name])):
                raise ContractError(f"{where}: {name} differs from spectrum readiness rule")
        f_values = (optional["f6"], optional["f7"], optional["f8"], optional["f9"])
        if counts["period_published"]:
            if not all(math.isfinite(value) for value in f_values):
                raise ContractError(f"{where}: published ProcDT fields must all be finite")
            published += 1
        elif not all(math.isnan(value) for value in f_values):
            raise ContractError(f"{where}: unpublished ProcDT fields must all be nan")
        ready += counts["spectrum_ready"]
        rows += 1
    if rows == 0:
        raise ContractError(f"{path}: no data rows")
    return rows, ready, published


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", required=True, type=Path)
    parser.add_argument("--fps", type=float, help="also verify the documented synthetic timestamp formula")
    parser.add_argument(
        "--engine-offset", type=float, default=0.0,
        help="constant startup-clock offset used with --fps (default 0)",
    )
    args = parser.parse_args()
    if args.fps is not None and (not math.isfinite(args.fps) or args.fps <= 0.0):
        parser.error("--fps must be positive and finite")
    if not math.isfinite(args.engine_offset) or args.engine_offset < 0.0:
        parser.error("--engine-offset must be finite and nonnegative")
    try:
        rows, ready, published = check(args.input, args.fps, args.engine_offset)
    except (OSError, UnicodeError, ContractError, csv.Error) as exc:
        print(f"OFFLINE_METRICS_TSV_ERROR {exc}", file=sys.stderr)
        return 1
    digest = hashlib.sha256(args.input.read_bytes()).hexdigest()
    print(
        f"OFFLINE_METRICS_TSV_OK rows={rows} columns=24 spectrum_ready={ready} "
        f"published={published} unpublished={rows - published} sha256={digest}"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
