#include "vibra/histh_statistics.hpp"

#include <cmath>
#include <limits>

namespace vibra::portable {

bool histh_weighted_summary(const float* counts, std::size_t bin_count,
                            float c_fps, HisthSummary& result) noexcept {
    static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559 &&
                      std::numeric_limits<float>::digits == 24,
                  "native binary32 arithmetic is required");
    if (counts == nullptr || bin_count < 2 || !std::isfinite(c_fps) || c_fps <= 0.0f) {
        return false;
    }
    for (std::size_t i = 0; i < bin_count; ++i) {
        if (!std::isfinite(counts[i]) || counts[i] < 0.0f) return false;
    }

    const float width = static_cast<float>(bin_count) - 1.0f;
    if (!std::isfinite(width) || width <= 0.0f) return false;

    // Volatile stores preserve the vendor routine's ordered SSE operations
    // instead of allowing FMA contraction or reassociation.
    volatile float total = 0.0f;
    volatile float weighted = 0.0f;
    float maximum = counts[0];
    float minimum = counts[0];
    std::int32_t peak = 0;
    for (std::size_t i = 0; i < bin_count; ++i) {
        const float count = counts[i];
        total = total + count;
        const float frequency = static_cast<float>(i) * c_fps / width;
        weighted = weighted + frequency * count;
        if (maximum < count) {
            maximum = count;
            peak = static_cast<std::int32_t>(i);
        }
        if (count < minimum) minimum = count;
    }
    const float sum = total;
    if (!std::isfinite(sum) || sum <= 0.0f) return false;
    const float mean = weighted / sum;
    volatile float squares = 0.0f;
    for (std::size_t i = 0; i < bin_count; ++i) {
        const float frequency = static_cast<float>(i) * c_fps / width;
        const float difference = frequency - mean;
        volatile float square = difference * difference;
        volatile float contribution = square * counts[i];
        squares = squares + contribution;
    }
    const float variance = squares / sum;
    HisthSummary summary;
    summary.mean_frequency = mean;
    summary.variance = variance;
    summary.sigma = std::sqrt(variance);
    summary.minimum_count = minimum;
    summary.maximum_count = maximum;
    summary.total_count = sum;
    summary.peak_bin = peak;
    if (!std::isfinite(summary.mean_frequency) || !std::isfinite(summary.variance) ||
        !std::isfinite(summary.sigma) || !std::isfinite(summary.maximum_count)) {
        return false;
    }
    result = summary;
    return true;
}

}  // namespace vibra::portable
