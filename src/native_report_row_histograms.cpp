#include "vibra/native_report_row_histograms.hpp"

#include "vibra/native_report_histogram.hpp"

#include <cmath>
#include <limits>

namespace vibra::portable {

bool produce_native_report_row_histograms(
    const float* row_samples, std::size_t row_count, std::size_t width,
    std::int32_t split, const std::int32_t* left,
    const std::int32_t* right, NativeReportRowHistograms256& result) noexcept {
    if (row_samples == nullptr || left == nullptr || right == nullptr ||
        row_count == 0 || width < 3 ||
        width > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) ||
        row_count > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) ||
        split < 1 || split > static_cast<std::int32_t>(width) - 2) {
        return false;
    }
    const std::int32_t width_i32 = static_cast<std::int32_t>(width);
    if (row_count > std::numeric_limits<std::size_t>::max() / width) {
        return false;
    }
    const std::size_t sample_count = row_count * width;

    // Bound the supported native producer inputs before any counting. All
    // samples are finite in [0,300], so both native entry conversions are in
    // their safe nonnegative-word domains. Bounds with an unsupported word
    // are declined rather than clipped by guesswork.
    for (std::size_t i = 0; i < sample_count; ++i) {
        const float sample = row_samples[i];
        if (!std::isfinite(sample) || sample < 0.0f || sample > 300.0f) {
            return false;
        }
    }
    for (std::size_t row = 0; row < row_count; ++row) {
        const std::int32_t l = left[row];
        const std::int32_t q = right[row];
        if (!(l == -1 || (l >= 0 && l < width_i32))) return false;
        if (!(q == -1 || (q >= 0 && q <= width_i32))) return false;
    }

    NativeReportRowHistograms256 candidate{};
    NativeHistogramEntry256 n_entry{};
    NativeHistogramEntry256 f_entry{};
    constexpr float kHalf = 0.5f;

    for (std::size_t row = 0; row < row_count; ++row) {
        const float* samples = row_samples + row * width;
        if (!native_histogram_n_entries_accumulate(samples, width, n_entry)) {
            return false;
        }

        // Every present bound visits the F helper, even when stop<=base.
        // Positive ranges accumulate floating counts and return their maximum.
        // Nonpositive ranges add no F counts, but still use the first sample
        // at base as the per-call maximum for the used histogram.
        // The native loop visits the P segment first, then Q, then next row.
        for (int segment = 0; segment < 2; ++segment) {
            const std::int32_t base = segment == 0 ? left[row] : split;
            const std::int32_t stop = segment == 0 ? split : right[row];
            if (base < 0 || stop < 0) continue;
            const std::int32_t length = stop - base;
            float maximum;
            if (length > 0) {
                if (!native_histogram_f_entries_accumulate(
                        samples + static_cast<std::size_t>(base),
                        static_cast<std::size_t>(length), base, f_entry)) {
                    return false;
                }
                maximum = f_entry.maximum;
            } else {
                maximum = samples[base];
            }
            const float biased = maximum < 0.0f
                ? maximum - kHalf : maximum + kHalf;
            const std::int32_t rounded = static_cast<std::int32_t>(biased);
            const std::uint32_t bin = rounded < 0 ? 0u :
                (rounded > 255 ? 255u : static_cast<std::uint32_t>(rounded));
            ++candidate.n_used[bin];
        }
    }

    candidate.f_aux = f_entry.counts;
    candidate.n_raw = n_entry.counts;
    candidate.f_aux[0] = 0;
    candidate.n_raw[0] = 0;
    candidate.n_used[0] = 0;
    result = candidate;
    return true;
}

}  // namespace vibra::portable
