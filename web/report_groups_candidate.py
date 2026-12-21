"""R83-observed group arithmetic over portable paired raw F6/F9 readings.

The three native windows were observed on one stream. This candidate applies
that arithmetic to *this portable stream's own* published pairs. It neither
invents readings nor claims the portable upstream is native-bit-equal.
"""
from __future__ import annotations

import math
import struct

SCHEMA = "vibra.portable-report-groups-candidate/v1"
SCOPE = "portable_own_raw_f6_raw_f9_groups_candidate_not_native_xml"
RULE = (
    "M=latest 28; M1=oldest 14; M2=newest 14; "
    "F6.M=median(raw F6), F6.S=population sigma(raw F6), F6.Vi=F6.S/F6.M; "
    "F9.M=min(binary32(10*F6.S),1), F9.S=population sigma(raw F9), F9.Vi=F9.S/F9.M; "
    "all divisions binary32"
)
WARNING = (
    "R83-observed native group arithmetic applied to this portable stream's own "
    "published F6 and F9 pairs. The portable raw upstream is not native-bit-equal; "
    "this is not a native-compatible M.xml factor table or a vendor report."
)
WINDOW_PAIRS = 28
HALF_PAIRS = 14


def _binary32(value: float) -> float:
    return struct.unpack("<f", struct.pack("<f", value))[0]


def _bits(value: float) -> str:
    return f"0x{struct.unpack('<I', struct.pack('<f', value))[0]:08X}"


def _measurement(value: float) -> dict[str, object]:
    return {"value": value, "binary32_bits": _bits(value)}


def _moments(values: list[float]) -> dict[str, dict[str, object]] | None:
    total = 0.0
    for value in values:
        total += float(value)
    mean = _binary32(total / len(values))
    if not math.isfinite(mean):
        return None
    squares = 0.0
    for value in values:
        difference = _binary32(float(value) - float(mean))
        squares += float(difference) * float(difference)
    variance = squares / len(values)
    sigma = (_binary32(math.sqrt(variance))
             if math.isfinite(variance) and variance >= 0.0 else math.nan)
    if not math.isfinite(sigma) or sigma < 0.0:
        return None
    ordered = sorted(values)
    middle_sum = _binary32(float(ordered[len(values) // 2 - 1]) +
                           float(ordered[len(values) // 2]))
    median = _binary32(middle_sum * 0.5)
    if not math.isfinite(median):
        return None
    return {
        "mean": _measurement(mean),
        "population_sigma": _measurement(sigma),
        "median": _measurement(median),
    }


def report_groups_candidate(rows: list[dict[str, str]]) -> dict[str, object]:
    pairs: list[tuple[float, float]] = []
    published_rows = 0
    leading_zero_pairs = 0
    for row in rows:
        if row.get("period_published") != "1":
            continue
        published_rows += 1
        values: list[float] = []
        try:
            for field in ("f6", "f9"):
                raw = float(row[field])
                value = _binary32(raw)
                if not math.isfinite(value):
                    raise ValueError("nonfinite")
                if value < 0.0:
                    raise ArithmeticError("negative")
                values.append(value)
        except (KeyError, TypeError, ValueError, OverflowError, struct.error):
            reason = "published row has missing, nonnumeric, nonfinite or overflowing f6 or f9"
            break
        except ArithmeticError:
            reason = "published f6 or f9 is negative"
            break
        f6, f9 = values
        if f6 == 0.0 or f9 == 0.0:
            if pairs:
                reason = "non-leading zero in f6 or f9 has unknown lifecycle"
                break
            leading_zero_pairs += 1
            continue
        pairs.append((f6, f9))
    else:
        reason = None

    common: dict[str, object] = {
        "schema": SCHEMA,
        "native_compatible": False,
        "scope": SCOPE,
        "source_measurements": ["f6", "f9"],
        "published_rows": published_rows,
        "leading_zero_pairs_dropped": leading_zero_pairs,
        "prepared_sample_pairs": len(pairs),
        "window_pairs_required": WINDOW_PAIRS,
    }
    if reason is None and len(pairs) < WINDOW_PAIRS:
        reason = "fewer than 28 positive paired readings"
    if reason is not None:
        return {**common, "status": "unavailable", "reason": reason, "groups": None}

    selected = pairs[-WINDOW_PAIRS:]
    raw_f6 = [pair[0] for pair in selected]
    raw_f9 = [pair[1] for pair in selected]
    groups: dict[str, object] = {}
    for name, first, count in (("M", 0, 28), ("M1", 0, 14), ("M2", 14, 14)):
        f6_moments = _moments(raw_f6[first:first + count])
        f9_moments = _moments(raw_f9[first:first + count])
        if f6_moments is None or f9_moments is None:
            return {**common, "status": "unavailable",
                    "reason": "raw moment is not finite binary32", "groups": None}
        f6_m = f6_moments["median"]["value"]
        f6_s = f6_moments["population_sigma"]["value"]
        f9_s = f9_moments["population_sigma"]["value"]
        assert isinstance(f6_m, float) and isinstance(f6_s, float) and isinstance(f9_s, float)
        if not f6_m > 0.0 or not f9_moments["median"]["value"] > 0.0:
            return {**common, "status": "unavailable",
                    "reason": "raw median is not finite positive binary32", "groups": None}
        scaled = _binary32(f6_s * 10.0)
        f9_m = scaled if scaled < 1.0 else 1.0
        f9_m = _binary32(f9_m)
        f6_vi = _binary32(f6_s / f6_m)
        f9_vi = _binary32(f9_s / f9_m)
        if not all(math.isfinite(value) for value in (f6_vi, f9_m, f9_vi)) or f9_m <= 0.0:
            return {**common, "status": "unavailable",
                    "reason": "normalized F9 factor is not finite positive binary32", "groups": None}
        groups[name] = {
            "selection": {"first_chronological_index": first, "count": count},
            "raw_f6": f6_moments,
            "raw_f9": f9_moments,
            "F6": {"M": _measurement(f6_m), "S": _measurement(f6_s),
                   "Vi": _measurement(f6_vi)},
            "F9": {"M": _measurement(f9_m), "S": _measurement(f9_s),
                   "Vi": _measurement(f9_vi)},
        }
    return {
        **common,
        "status": "available",
        "warning": WARNING,
        "rule": RULE,
        "scope_note": "latest 28 positive paired published rows; repeat positive pairs are retained",
        "selected_binary32_bits": {
            "f6": [_bits(value) for value in raw_f6],
            "f9": [_bits(value) for value in raw_f9],
        },
        "groups": groups,
    }
