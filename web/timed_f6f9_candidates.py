"""Portable candidate projection for the observed native F6/F9 timed aggregation.

The timing and binary32 rules were checked against observed native direct
F6/F9 samples in R58. R81 added the native F9 report specialization: the
mapped F6 report sigma is multiplied by binary32(10.0), then limited to 1.0.
This production artifact projects the *portable stream's own* published F6/F9
samples through that rule. R59 showed those raw streams are not bit-equal to
the native direct scalars, so this is an explicitly non-native candidate, not
an M.xml writer, not a calibration, and not a completed measurement upstream.
"""
from __future__ import annotations

import math
import struct

SCHEMA = "vibra.portable-timed-f6f9-candidates/v1"
F9_M_UPPER_BOUND = 1.0
WINDOWS = {
    "M": (15.0, 17.0),
    "M1": (15.0, 16.0),
    "M2": (16.0, 17.0),
}


def _f32(value: float) -> float:
    return struct.unpack("<f", struct.pack("<f", value))[0]


def saturating_f9_m_from_f6_sigma(f6_sigma: float) -> float:
    """Apply R81's observed binary32 multiply followed by the upper bound.

    The input is an already-validated, finite, nonnegative binary32 sigma.
    A product at or above one is saturated without first trying to represent
    an overflowing double as a finite binary32. This also covers the native
    ``mulss -> +infinity, minss -> 1.0f`` path for a very large F6 sigma.
    """
    sigma = float(f6_sigma)
    if not math.isfinite(sigma) or sigma < 0.0:
        raise ValueError("F6 sigma must be finite and nonnegative")
    product = 10.0 * sigma
    if product >= F9_M_UPPER_BOUND:
        return F9_M_UPPER_BOUND
    try:
        rounded = _f32(product)
    except OverflowError:
        return F9_M_UPPER_BOUND
    return min(rounded, F9_M_UPPER_BOUND)


def _hex(value: float) -> str:
    return f"0x{struct.unpack('<I', struct.pack('<f', value))[0]:08X}"


def _triple(values: list[float]) -> dict[str, object] | None:
    count = len(values)
    if not count:
        return None
    ordered = sorted(values)
    if count % 2:
        median = ordered[count // 2]
    else:
        median = _f32((float(ordered[count // 2 - 1]) + float(ordered[count // 2])) / 2.0)
    total = 0.0
    for value in values:
        total = total + float(value)
    mean = total / count
    if not math.isfinite(mean):
        return None
    squares = 0.0
    for value in values:
        difference = float(value) - mean
        squares = squares + difference * difference
    variance = squares / count
    if not math.isfinite(variance) or variance < 0.0:
        return None
    sigma = _f32(math.sqrt(variance))
    if not math.isfinite(median) or median <= 0.0 or not math.isfinite(sigma) or sigma < 0.0:
        return None
    return {"M": median, "S": sigma, "Vi": 0.0}


def _unavailable(reason: str) -> dict[str, object]:
    return {
        "schema": SCHEMA,
        "status": "unavailable",
        "reason": reason,
        "native_compatible": False,
        "scope": "portable_raw_f6_f9_timed_window_candidates_not_native_xml",
        "groups": None,
        "windows": {name: {"begin_exclusive": lo, "end_inclusive": hi}
                    for name, (lo, hi) in WINDOWS.items()},
    }


def timed_window_candidates(rows: list[dict[str, str]]) -> dict[str, object]:
    """Return six candidate triples without zero-filling unavailable windows."""
    streams: dict[str, list[tuple[float, float]]] = {"F6": [], "F9": []}
    leading_zeros = {"F6": 0, "F9": 0}
    last_time: float | None = None
    for row in rows:
        if row.get("period_published") != "1":
            continue
        try:
            time_value = float(row["time_s"])
            raw_values = {"F6": float(row["f6"]), "F9": float(row["f9"])}
        except (KeyError, TypeError, ValueError):
            return _unavailable("published row lacks numeric time_s/f6/f9")
        if not math.isfinite(time_value) or time_value <= 0.0:
            return _unavailable("published row has invalid timestamp")
        if last_time is not None and time_value < last_time:
            return _unavailable("published timestamps are not nondecreasing")
        last_time = time_value
        for factor, raw in raw_values.items():
            try:
                value = _f32(raw)
            except (OverflowError, struct.error):
                return _unavailable(f"published {factor} is outside binary32 range")
            if not math.isfinite(value) or value < 0.0:
                return _unavailable(f"published {factor} is not finite nonnegative binary32")
            if value == 0.0:
                if streams[factor]:
                    return _unavailable(f"published {factor} is zero after a positive sample")
                leading_zeros[factor] += 1
                continue
            streams[factor].append((time_value, value))
    if not streams["F6"] or not streams["F9"]:
        return _unavailable("no positive published samples")

    groups: dict[str, object] = {}
    try:
        for name, (lo, hi) in WINDOWS.items():
            values: dict[str, list[float]] = {}
            for factor in ("F6", "F9"):
                values[factor] = [value for time_value, value in streams[factor]
                                  if lo < time_value <= hi]
                if not values[factor]:
                    return _unavailable(f"no published {factor} sample in window {name}")
            f6 = _triple(values["F6"])
            f9 = _triple(values["F9"])
            if f6 is None or f9 is None or not float(f6["S"]) > 0.0:
                return _unavailable(f"degenerate or non-finite statistics in window {name}")
            f9["M"] = saturating_f9_m_from_f6_sigma(float(f6["S"]))
            if not math.isfinite(float(f9["M"])) or not float(f9["M"]) > 0.0:
                return _unavailable(f"invalid F9.M relation in window {name}")
            f6["Vi"] = _f32(float(f6["S"]) / float(f6["M"]))
            f9["Vi"] = _f32(float(f9["S"]) / float(f9["M"]))
            for factor, triple in (("F6", f6), ("F9", f9)):
                for metric in ("M", "S", "Vi"):
                    value = float(triple[metric])
                    if not math.isfinite(value) or value < 0.0:
                        return _unavailable(f"invalid {factor}.{metric} in window {name}")
                triple["binary32_bits"] = {metric: _hex(float(triple[metric]))
                                          for metric in ("M", "S", "Vi")}
                triple["selected_samples"] = len(values[factor])
            groups[name] = {"F6": f6, "F9": f9}
    except (OverflowError, struct.error, ZeroDivisionError):
        return _unavailable("binary32 range failure while aggregating timed windows")
    return {
        "schema": SCHEMA,
        "status": "available",
        "native_compatible": False,
        "scope": "portable_raw_f6_f9_timed_window_candidates_not_native_xml",
        "warning": (
            "Observed native aggregation rule, including R81's binary32 multiply and 1.0 upper bound on F9.M, projected onto portable published f6/f9. "
            "Portable raw streams were not bit-equal to native direct scalars in R59; "
            "these values are candidates only and must not be emitted as native-compatible _M.xml."
        ),
        "windows": {name: {"begin_exclusive": lo, "end_inclusive": hi}
                    for name, (lo, hi) in WINDOWS.items()},
        "streams": {
            factor: {"positive_samples": len(streams[factor]),
                     "leading_zeros_dropped": leading_zeros[factor]}
            for factor in ("F6", "F9")
        },
        "groups": groups,
    }
