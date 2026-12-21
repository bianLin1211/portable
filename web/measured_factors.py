"""Measured report-factor candidates from published default-stream samples.

This is deliberately not an M.xml writer.  The original two entries are the
coarse published-F6 sample-deviation candidate retained for API compatibility;
later native capture showed that this statistic is not the native report
normalization.  The additive ``timed_window_candidates`` field contains the
observed timed aggregation projected onto this portable stream's own values.
The additive ``normalized_f6_candidate`` applies the R77-observed median and
population-sigma normalization to this stream's own published F6 readings.
R81's observed F9.M upper bound of 1.0 is applied after binary32 multiplication
in both F9.M candidates. R83's three group windows are applied to this stream's
own paired published F6/F9 readings by ``report_groups_candidate``. None is a
vendor-compatible result and no absent factor is zero-filled.
"""
from __future__ import annotations

import math
import struct

from timed_f6f9_candidates import saturating_f9_m_from_f6_sigma, timed_window_candidates
from normalized_f6_candidate import normalized_f6_candidate
from report_groups_candidate import report_groups_candidate

SCHEMA = "vibra.measured-factor-candidates/v3"
RULE = "min(binary32(1), binary32(10 * binary32(sample_sd(binary32(f6), ddof=1))))"


class FactorInputError(ValueError):
    pass


def binary32(value: float) -> float:
    try:
        return struct.unpack("<f", struct.pack("<f", value))[0]
    except (OverflowError, struct.error) as exc:
        raise FactorInputError("value is outside the finite binary32 range") from exc


def _published_f6(rows: list[dict[str, str]]) -> list[float]:
    samples: list[float] = []
    for row in rows:
        if row.get("period_published") != "1":
            continue
        try:
            raw = float(row["f6"])
        except (KeyError, TypeError, ValueError) as exc:
            raise FactorInputError("published ProcDT row has no numeric f6") from exc
        value = binary32(raw)
        if not math.isfinite(value):
            raise FactorInputError("published ProcDT row has a non-finite f6")
        samples.append(value)
    return samples


def measured_factor_candidates(rows: list[dict[str, str]]) -> dict[str, object]:
    """Return the measured F6 deviation and its checked F9.M relation.

    The two entries are the two sides of one checked report relation, not two
    independent recovered algorithms.  Neither entry is an XML serialization
    of the vendor's complete report factor table.
    """
    samples = _published_f6(rows)
    count = len(samples)
    common: dict[str, object] = {
        "status": "unavailable",
        "value": None,
        "binary32_bits": None,
        "required_published_samples": 2,
        "published_samples": count,
        "source_measurement": "f6",
    }
    sd_entry = {
        **common,
        "symbol": "F6.S",
        "aggregation": "binary32(sample_sd(binary32(f6), ddof=1))",
        "evidence": "legacy coarse candidate over all published F6 samples; retained for compatibility, not the native normalized F6.S",
    }
    factor_entry = {
        **common,
        "symbol": "F9.M",
        "aggregation": RULE,
        "evidence": "legacy coarse candidate paired with F6.S by binary32(10 * S), then capped at 1.0 as observed in R81; the coarse F6.S upstream is still not a native F9.M reconstruction",
    }
    if count >= 2:
        mean = math.fsum(samples) / count
        squared = math.fsum((value - mean) ** 2 for value in samples)
        sd_float = binary32(math.sqrt(squared / (count - 1)))
        if not math.isfinite(sd_float):
            raise FactorInputError("F6 sample deviation is not finite binary32")
        factor = saturating_f9_m_from_f6_sigma(sd_float)
        measured = {
            "status": "available",
            "published_samples": count,
            "f6_mean": mean,
        }
        sd_entry.update({
            **measured,
            "value": sd_float,
            "binary32_bits": f"0x{struct.unpack('<I', struct.pack('<f', sd_float))[0]:08X}",
        })
        factor_entry.update({
            **measured,
            "value": factor,
            "binary32_bits": f"0x{struct.unpack('<I', struct.pack('<f', factor))[0]:08X}",
            "f6_sample_sd_binary32": sd_float,
        })
    return {
        "schema": SCHEMA,
        "scope": "partial_report_factor_candidate_not_vendor_xml",
        "native_compatible": False,
        "warning": "Legacy factors are coarse candidates retained for compatibility. timed_window_candidates, normalized_f6_candidate, and report_groups_candidate project observed native aggregation rules onto portable published values; none is native-compatible because the portable raw upstream differs. Absent native M items and histograms are omitted, not zero-filled.",
        "factors": [sd_entry, factor_entry],
        "timed_window_candidates": timed_window_candidates(rows),
        "normalized_f6_candidate": normalized_f6_candidate(rows),
        "report_groups_candidate": report_groups_candidate(rows),
    }
