"""Native histogram-summary arithmetic recovered from ViStatHist.dll.

This is the downstream arithmetic used by the vendor viewer for a histH
block, not an upstream producer of the histogram counts.  The recovered
function is ``FUN_180013960`` in ViStatHist.dll (SHA-256
B764F4B306E464FD84BA70827453458473236AB0CE96C3ECF4192C2A6753D55A).

For a non-empty non-negative count array and a positive finite cFPS:

    width = float32(float32(len(counts)) - 1.0f)
    x[i]  = float32(float32(i * cFPS) / width)
    total = sum_float32(counts)
    M     = float32(sum_float32(x[i] * counts[i]) / total)
    D     = float32(sum_float32((x[i] - M) ** 2 * counts[i]) / total)
    S     = float32(sqrt_float32(D))

The native code computes the sums in sequential binary32 operations.  The
sports of these summaries are established on stored native histH arrays;
how the upstream engine produces the counts is a separate question.
"""

from __future__ import annotations

import math
import struct
from collections.abc import Sequence


def float32(value: float) -> float:
    """Round a finite value to IEEE-754 binary32."""
    result = struct.unpack("<f", struct.pack("<f", value))[0]
    if not math.isfinite(result):
        raise ValueError("value is not finite in binary32")
    return result


def histh_weighted_statistics(counts: Sequence[float], c_fps: float) -> dict[str, float | int]:
    """Return M, D, S, vMin, vMax, xMax and count sum for native-style counts.

    ``xMax`` is the first bin attaining vMax (strict greater-than update),
    matching the vendor routine's peak scan.  ``xMaxA`` is not assigned by
    this routine and is deliberately not returned or guessed.
    """
    if not counts:
        raise ValueError("counts must not be empty")
    if not math.isfinite(c_fps) or c_fps <= 0.0:
        raise ValueError("c_fps must be positive and finite")
    c_fps = float32(c_fps)
    if not math.isfinite(c_fps) or c_fps <= 0.0:
        raise ValueError("c_fps must remain positive and finite in binary32")

    values: list[float] = []
    for count in counts:
        if not math.isfinite(count) or count < 0.0:
            raise ValueError("counts must be non-negative and finite")
        converted = float32(float(count))
        values.append(converted)

    width = float32(float32(float(len(values))) - float32(1.0))
    if width <= 0.0:
        raise ValueError("at least two bins are required for the native frequency grid")

    total = float32(0.0)
    weighted = float32(0.0)
    v_max = values[0]
    v_min = values[0]
    x_max = 0
    for index, count in enumerate(values):
        total = float32(total + count)
        frequency = float32(float32(float32(float(index)) * c_fps) / width)
        weighted = float32(weighted + float32(frequency * count))
        if v_max < count:
            v_max = count
            x_max = index
        if count < v_min:
            v_min = count
    if total <= 0.0:
        raise ValueError("a zero-mass histogram has no native summaries")

    mean = float32(weighted / total)
    squared_deviations = float32(0.0)
    for index, count in enumerate(values):
        frequency = float32(float32(float32(float(index)) * c_fps) / width)
        difference = float32(frequency - mean)
        squared_deviations = float32(
            squared_deviations + float32(float32(difference * difference) * count)
        )
    variance = float32(squared_deviations / total)
    sigma = float32(math.sqrt(variance))
    return {
        "M": mean,
        "D": variance,
        "S": sigma,
        "vMin": v_min,
        "vMax": v_max,
        "xMax": x_max,
        "count_sum": total,
    }
