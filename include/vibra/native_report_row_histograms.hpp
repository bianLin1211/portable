#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace vibra::portable {

// High-mode row producer reconstructed from ViEngine.dll RVA 0x392690,
// restricted to the caller-supplied sample/bound domain whose three published
// 256-bin arrays were checked against the pinned native producer. These are
// single-pass working histograms, not report-window totals or XML fields.
struct NativeReportRowHistograms256 {
    std::array<std::uint32_t, 256> f_aux{};
    std::array<std::uint32_t, 256> n_raw{};
    std::array<std::uint32_t, 256> n_used{};
};

// row_samples holds row_count contiguous rows of width binary32 samples.
// Bounds are signed int32: left[r] is either -1 or a column in [0,width-1],
// right[r] is either -1 or a column in [0,width], and split is in
// [1,width-2] with width at least 3. These restrictions preserve the validated native paths without
// guessing how out-of-frame bounds or arbitrary negative values behave.
//
// For every row, N counts all width samples. The two F half-open ranges are
// [left[r],split) and [split,right[r]). Positive ranges add floating counts;
// empty or reversed ranges leave those counts unchanged. Crucially, every
// present (nonnegative) left/right bound still invokes the native F helper:
// its independently rounded maximum selects a used-bin vote, using the first
// sample at the range start when the range has no positive length. N uses
// nearest-even rounding, the signed low word and an upper clamp at 255. F
// uses binary32 +0.5 truncation for used bins. The native producer clears
// bin 0 of all three published arrays. On rejection result is unchanged; no
// memory is allocated.
bool produce_native_report_row_histograms(
    const float* row_samples, std::size_t row_count, std::size_t width,
    std::int32_t split, const std::int32_t* left,
    const std::int32_t* right, NativeReportRowHistograms256& result) noexcept;

}  // namespace vibra::portable
