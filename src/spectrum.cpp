#include "vibra/spectrum.hpp"

#include <cstddef>
#include <cstdint>

namespace vibra::portable {
namespace {

// Keep each accumulation in binary32, including intermediate unrolling steps.
inline float add_f32(float a, float b) noexcept {
    volatile float result = a + b;
    return result;
}

float sum_band(const float* spectrum, std::size_t begin, std::size_t end) noexcept {
    float total = 0.0f;
    std::size_t i = begin;
    for (; i + 3 < end; i += 4) {
        total = add_f32(total, spectrum[i]);
        total = add_f32(total, spectrum[i + 1]);
        total = add_f32(total, spectrum[i + 2]);
        total = add_f32(total, spectrum[i + 3]);
    }
    for (; i < end; ++i) {
        total = add_f32(total, spectrum[i]);
    }
    return total;
}

} // namespace

SpectrumTension spectrum_tension(const float* spectrum, std::size_t count) noexcept {
    SpectrumTension result;
    if (spectrum == nullptr || count == 0) return result;

    // Native state stores int32 count. All supported fixtures use positive
    // counts; avoid reading outside a wasteful count and preserve small-n edges.
    const std::size_t quarter = count / 4;
    const std::size_t half = count / 2;
    float low_average = 0.0f;
    float high_average = 0.0f;
    if (quarter > 1) {
        low_average = sum_band(spectrum, 1, quarter);
        low_average = float(low_average / float(std::uint32_t(quarter - 1)));
    }
    if (quarter < half) {
        high_average = sum_band(spectrum, quarter, half);
        high_average = float(high_average / float(std::uint32_t(half - quarter)));
    }
    const float total = add_f32(low_average, high_average);
    if (total > 0.0f) {
        result.f5x = float(high_average / total);
    }
    if (low_average > 0.0f) {
        result.high_to_low_ratio = float(high_average / low_average);
    }
    return result;
}

} // namespace vibra::portable
