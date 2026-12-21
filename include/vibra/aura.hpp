#pragma once

#include "vibra/histogram.hpp"

#include <cstddef>
#include <cstdint>

namespace vibra::portable {

// One exported row of an aura release view. Widths are cwl/cwr and colors
// are aColorL/aColorR from the native statistics. No locking or I/O is owned
// by this layer: the caller supplies an immutable snapshot of one view.
struct AuraLine {
    std::int32_t width_left;
    std::int32_t width_right;
    std::int32_t color_left;
    std::int32_t color_right;
};

// Reconstruct the native statHistW histogram from one exported Aura view:
// each positive left/right width is added to the bin selected by that side's
// color. Rows from different views must not be mixed. The output is always
// cleared first. Returns false for a null row array with nonzero count, a
// negative width, a positive width with color outside 0..255, or int32 count
// overflow. This is the Aura-row -> integer-histogram edge only; generating
// those rows from camera frames is a separate, unimplemented front-end layer.
bool width_histogram(const AuraLine* rows, std::size_t count,
                     Histogram256& output) noexcept;

// Native P16 "comfort normal" from an integer histogram. The caller supplies
// the raw GetStatHist snapshot that the native runtime actually uses for P16
// (observed for statistic id 123 in the benchmark configuration), not the
// normalized float getter view. Supported count: 1..256. Counts must be
// nonnegative. Invalid inputs, an empty histogram, or a degenerate width
// return zero. Empty bins are ignored in the fit and in its error terms.
float comfort_normal(const std::int32_t* histogram, std::size_t count) noexcept;

// Native P7 anger from the same raw integer histogram (GetStatHist id 123 in
// the benchmark configuration). Bin zero is excluded. The mean is rounded to
// the nearest integer, variance is computed around that rounded mean, and the
// result is (modal_bin + 4 * sqrt(variance)) / 512. The first bin wins a tie
// for the mode. Supported count: 2..256; counts must be nonnegative. Invalid,
// empty, or zero-total inputs return zero. Accumulation uses 64-bit integers
// to avoid signed-overflow UB; the native-compatible arithmetic domain is the
// captured integer histogram range.
float anger(const std::int32_t* histogram, std::size_t count) noexcept;

// Native-compatible P6 stress: mean relative disparity of color and width on
// rows where both sides are positive. Returns 0 if no row is eligible and
// clamps the result to 1. Rows must all belong to the same release view.
float stress(const AuraLine* rows, std::size_t count) noexcept;

// Native-compatible P17 comfort/symmetry:
// rows with both widths zero are ignored. A one-sided row contributes 1 to
// both disagreement sums. A two-sided row contributes its relative width
// difference and, only when colors differ, their normalized difference.
float comfort_symmetry(const AuraLine* rows, std::size_t count) noexcept;

// Native P18 combination of P16 (comfort_n) and P17 (comfort_symmetry).
float average_comfort(float comfort_n, float comfort_symmetry) noexcept;

}  // namespace vibra::portable
