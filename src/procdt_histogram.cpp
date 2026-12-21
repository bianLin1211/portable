#include "vibra/procdt_histogram.hpp"

#include <cmath>
#include <limits>

namespace vibra::portable {

bool procdt_quantize_histogram(const float* samples, std::size_t count,
                               ProcdtHistogram256& result) noexcept {
    static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559 &&
                      std::numeric_limits<float>::digits == 24,
                  "native binary32 arithmetic is required");
    result = ProcdtHistogram256{};
    if (samples == nullptr && count != 0) return false;

    const float sentinel = std::numeric_limits<float>::max();
    float peak = 0.0f;
    for (std::size_t i = 0; i < count; ++i) {
        const float value = samples[i];
        if (value == sentinel || value == 0.0f) continue;
        // Native MAXSS keeps the accumulated peak when value is NaN or
        // negative; +infinity is not filtered.
        if (value > peak) peak = value;
    }
    const float minimum_peak = 1.0e-4f;
    if (minimum_peak > peak) peak = minimum_peak;

    // Find the first decade for which roundf(decade * peak) is nonzero.
    // peak >= 1e-4 bounds this loop on the observed path, including +inf.
    int decade = 1;
    while (std::roundf(static_cast<float>(decade) * peak) == 0.0f) {
        decade *= 10;
    }
    const float decade_f = static_cast<float>(decade);
    const float denominator = std::ceilf(decade_f * peak) / decade_f;

    for (std::size_t i = 0; i < count; ++i) {
        const float value = samples[i];
        if (value == sentinel || value == 0.0f) continue;
        const float rounded =
            std::roundf((value * 255.0f) / denominator);
        // CVTTSS2SI yields INT_MIN for NaN/infinity/out-of-range values;
        // the native signed clamp then selects bin zero.
        std::int64_t index = 0;
        if (rounded >= -2147483648.0f && rounded < 2147483648.0f) {
            index = static_cast<std::int64_t>(rounded);
        }
        std::uint32_t bin = 0;
        if (index > 255) {
            bin = 255;
        } else if (index > 0) {
            bin = static_cast<std::uint32_t>(index);
        }
        ++result.counts[bin];
    }
    result.scale = denominator;
    return true;
}

float procdt_population_stddev(const float* samples, std::size_t count) noexcept {
    if (samples == nullptr || count == 0) return 0.0f;
    const float sentinel = std::numeric_limits<float>::max();
    // Volatile forces the native ordered sub/mul/add operations instead of
    // contraction into an FMA or reassociation by another compiler.
    volatile float sum = 0.0f;
    std::size_t valid = 0;
    for (std::size_t i = 0; i < count; ++i) {
        if (samples[i] == sentinel) continue;
        sum = sum + samples[i];
        ++valid;
    }
    if (valid == 0) return 0.0f;
    const float n = static_cast<float>(valid);
    const float mean = sum / n;
    volatile float squares = 0.0f;
    for (std::size_t i = 0; i < count; ++i) {
        if (samples[i] == sentinel) continue;
        const float difference = mean - samples[i];
        squares = squares + difference * difference;
    }
    return std::sqrt(squares / n);
}

}  // namespace vibra::portable
