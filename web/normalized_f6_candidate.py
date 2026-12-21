"""Observed F6 report normalization applied to portable raw F6 readings.

R77 traced one native report-normalization call: full-window mean and
population sigma, followed by the average of the two middle ordered
readings.  This module applies that arithmetic to this portable stream's
own ``period_published=1`` F6 readings.  It does not derive those readings
from pixels, reproduce the native upstream, or emit a vendor XML report.
"""
from __future__ import annotations

import math
import struct

SCHEMA = "vibra.portable-normalized-f6-candidate/v1"
WINDOW = 14
SCOPE = "portable_own_raw_f6_normalization_candidate_not_native_xml"


def _binary32(value: float) -> float:
    return struct.unpack("<f", struct.pack("<f", value))[0]


def _bits(value: float) -> str:
    return f"0x{struct.unpack('<I', struct.pack('<f', value))[0]:08X}"


def _measurement(value: float) -> dict[str, object]:
    return {"value": value, "binary32_bits": _bits(value)}


def _unavailable(published_rows: int, reason: str) -> dict[str, object]:
    return {
        "schema": SCHEMA,
        "status": "unavailable",
        "reason": reason,
        "native_compatible": False,
        "scope": SCOPE,
        "published_rows": published_rows,
        "window_size_required": WINDOW,
        "source_measurement": "f6",
        "F6": None,
    }


def normalized_f6_candidate(rows: list[dict[str, str]]) -> dict[str, object]:
    """Return a non-native F6 M/S/Vi candidate, or an explicit unavailable result.

    Only a contiguous tail of fourteen positive, finite published F6 readings
    is used.  Leading zeros are not readings; consecutive equal binary32
    samples are collapsed.  A zero after a positive sample is treated as
    unknown lifecycle and makes the candidate unavailable rather than being
    guessed away.  No unavailable field is zero-filled.
    """
    samples: list[float] = []
    published_rows = 0
    leading_zeros = 0
    collapsed = 0
    previous_bits: str | None = None
    for row in rows:
        if row.get("period_published") != "1":
            continue
        published_rows += 1
        try:
            raw = float(row["f6"])
        except (KeyError, TypeError, ValueError):
            return _unavailable(published_rows, "published row has no numeric f6")
        try:
            value = _binary32(raw)
        except (OverflowError, struct.error):
            return _unavailable(published_rows, "published f6 is outside binary32 range")
        if not math.isfinite(value):
            return _unavailable(published_rows, "published f6 is not finite")
        if value < 0.0:
            return _unavailable(published_rows, "published f6 is negative")
        if value == 0.0:
            if samples:
                return _unavailable(published_rows, "non-leading zero has unknown lifecycle")
            leading_zeros += 1
            continue
        encoded = _bits(value)
        if encoded == previous_bits:
            collapsed += 1
            continue
        samples.append(value)
        previous_bits = encoded

    if len(samples) < WINDOW:
        return _unavailable(published_rows,
                             f"fewer than {WINDOW} positive change samples")

    tail = samples[-WINDOW:]
    total = 0.0
    for value in tail:
        total = total + float(value)
    mean = _binary32(total / WINDOW)
    if not math.isfinite(mean):
        return _unavailable(published_rows, "full-window mean is not finite binary32")

    squares = 0.0
    for value in tail:
        difference = _binary32(float(value) - float(mean))
        squares = squares + float(difference) * float(difference)
    variance = squares / WINDOW
    sigma = _binary32(math.sqrt(variance)) if math.isfinite(variance) and variance >= 0.0 else math.nan
    if not math.isfinite(sigma) or sigma < 0.0:
        return _unavailable(published_rows,
                            "population sigma is not finite nonnegative binary32")

    ordered = sorted(tail)
    # Native R77 evidence adds and multiplies the two middle values as
    # binary32 (addss followed by mulss 0.5f), then stores the result.
    middle_sum = _binary32(float(ordered[WINDOW // 2 - 1]) +
                           float(ordered[WINDOW // 2]))
    median = _binary32(middle_sum * 0.5)
    if not math.isfinite(median) or median <= 0.0:
        return _unavailable(published_rows, "median is not finite positive binary32")
    ratio = _binary32(float(sigma) / float(median))
    if not math.isfinite(ratio):
        return _unavailable(published_rows, "Vi is not finite binary32")

    return {
        "schema": SCHEMA,
        "status": "available",
        "native_compatible": False,
        "scope": SCOPE,
        "warning": (
            "Arithmetic recovered from one native F6 normalization capture, "
            "applied to portable published F6 values. Portable raw upstream "
            "is not native-bit-equal; this is not a native-compatible M.xml "
            "factor or a vendor report."
        ),
        "source_measurement": "f6",
        "rule": "F6 M = binary32 mean of two middle ordered values; S = population sigma; Vi = S/M",
        "published_rows": published_rows,
        "prepared_samples": len(samples),
        "leading_zeros_dropped": leading_zeros,
        "consecutive_equal_collapsed": collapsed,
        "window_size_required": WINDOW,
        "selected_tail_binary32_bits": [_bits(value) for value in tail],
        "full_window": {
            "mean": _measurement(mean),
            "population_sigma": _measurement(sigma),
        },
        "F6": {
            "M": _measurement(median),
            "S": _measurement(sigma),
            "Vi": _measurement(ratio),
        },
    }
