#include "vibra/histogram.hpp"

#include <cstring>

namespace vibra::portable {

namespace {

// Fixed binary32 -> signed int32 conversion with round-to-nearest, ties-even.
// Out-of-range values and non-finite inputs produce the indefinite word, also
// returned by VCVTPS2DQ for those inputs under the default MXCSR mode.
std::uint32_t rounded_i32_bits_nearest_even(float value) noexcept {
    std::uint32_t bits = 0;
    static_assert(sizeof(bits) == sizeof(value), "binary32 layout required");
    std::memcpy(&bits, &value, sizeof(bits));
    const bool negative = (bits >> 31) != 0;
    const std::uint32_t exponent = (bits >> 23) & 0xffu;
    const std::uint32_t mantissa = bits & 0x7fffffu;

    if (exponent >= 255u) return 0x80000000u;
    if (exponent < 126u) return 0;
    if (exponent == 126u) {
        if (mantissa == 0) return 0;  // Halfway ties to even zero.
        return negative ? 0xffffffffu : 1u;
    }

    const int unbiased = static_cast<int>(exponent) - 127;
    const std::uint64_t significand = 0x800000ull | mantissa;
    std::uint64_t magnitude = 0;
    if (unbiased <= 22) {
        const unsigned shift = static_cast<unsigned>(23 - unbiased);
        magnitude = significand >> shift;
        const std::uint64_t remainder =
            significand & ((std::uint64_t{1} << shift) - 1u);
        const std::uint64_t halfway = std::uint64_t{1} << (shift - 1u);
        if (remainder > halfway ||
            (remainder == halfway && (magnitude & 1u) != 0)) {
            ++magnitude;
        }
    } else {
        if (unbiased > 30) return 0x80000000u;
        magnitude = significand << (unbiased - 23);
        if ((!negative && magnitude > 0x7fffffffull) ||
            (negative && magnitude > 0x80000000ull)) {
            return 0x80000000u;
        }
    }
    return negative ? 0u - static_cast<std::uint32_t>(magnitude)
                    : static_cast<std::uint32_t>(magnitude);
}

}  // namespace

NormalizedHistogram256 normalize_histogram(const Histogram256& bins) noexcept {
    NormalizedHistogram256 result{};
    std::int32_t peak = 0;
    for (std::int32_t value : bins) {
        if (value > peak) peak = value;
    }
    if (peak == 0) return result;
    const float scale = static_cast<float>(peak);
    for (std::size_t i = 0; i < bins.size(); ++i) {
        result[i] = static_cast<float>(bins[i]) / scale;
    }
    return result;
}

bool quantize_histogram_permille(const NormalizedHistogram256& normalized,
                                 Histogram256& scaled) noexcept {
    scaled.fill(0);
    for (float value : normalized) {
        if (!(value >= 0.0f && value <= 1.0f)) return false;
    }
    for (std::size_t i = 0; i < normalized.size(); ++i) {
        // The multiply is evaluated in binary32; truncation toward zero is the
        // conversion already used by the native frequency-histogram view.
        const float product = normalized[i] * 1000.0f;
        scaled[i] = static_cast<std::int32_t>(product);
    }
    return true;
}

bool histogram_rounded_f32(const float* values,
                           std::size_t count,
                           std::uint32_t* histogram,
                           std::int32_t bin_count) noexcept {
    if (histogram == nullptr || bin_count < 1 || bin_count > 32767) return false;
    if ((count & 7u) != 0 || count > static_cast<std::size_t>(0x7fffffff)) {
        return false;
    }
    if (count != 0 && values == nullptr) return false;
    for (std::size_t i = 0; i < static_cast<std::size_t>(bin_count); ++i) {
        histogram[i] = 0;
    }
    const std::uint32_t limit = static_cast<std::uint32_t>(bin_count);
    for (std::size_t i = 0; i < count; ++i) {
        // Unsigned comparison excludes negative results, whose two's-complement
        // word has the high bit set, and the indefinite 0x80000000 result.
        const std::uint32_t converted = rounded_i32_bits_nearest_even(values[i]);
        if (converted < limit) ++histogram[converted];
    }
    return true;
}

}  // namespace vibra::portable
