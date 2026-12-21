#pragma once

#include <cstddef>
#include <cstdint>

namespace vibra::portable {

// Summary fields written by the vendor histH viewer for one count series.
// These are binary32 values; they are not counts normalized to a probability
// distribution. The weighted statistics describe the frequency grid
// x[i] = i * cFPS / (bin_count - 1) with raw count mass.
struct HisthSummary {
    float mean_frequency = 0.0f;  // native record field M
    float variance = 0.0f;        // native record field D
    float sigma = 0.0f;           // native record field S = sqrtf(D)
    float minimum_count = 0.0f;
    float maximum_count = 0.0f;
    float total_count = 0.0f;     // binary32 sum of the raw counts
    std::int32_t peak_bin = 0;    // first bin attaining maximum_count
};

// Recovered ordered binary32 arithmetic of ViStatHist.dll FUN_180013960.
// Accepts at least two finite non-negative binary32 counts, a positive finite
// cFPS, and a positive finite total count. The update of peak_bin is strict,
// so tied peaks retain the first bin. Invalid input returns false without
// changing result. xMaxA is assigned elsewhere in the vendor format and is
// deliberately absent here. This summary routine does not produce counts.
bool histh_weighted_summary(const float* counts, std::size_t bin_count,
                            float c_fps, HisthSummary& result) noexcept;

}  // namespace vibra::portable
