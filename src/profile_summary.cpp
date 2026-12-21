#include "vibra/profile_summary.hpp"

#include <cstring>
#include <limits>

namespace vibra::portable {
namespace {

static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559,
              "binary32 float required");
static_assert(sizeof(std::int32_t) == 4 && sizeof(std::uint32_t) == 4,
              "32-bit integer types required");

std::uint32_t float_bits(float value) noexcept {
    std::uint32_t result = 0;
    std::memcpy(&result, &value, sizeof(result));
    return result;
}

bool finite_bits(std::uint32_t value_bits) noexcept {
    return (value_bits & 0x7f800000u) != 0x7f800000u;
}

std::int32_t signed32_bits(std::uint32_t value_bits) noexcept {
    std::int32_t result = 0;
    std::memcpy(&result, &value_bits, sizeof(result));
    return result;
}

// Integer implementation of cvttss2si eax, xmm: truncate toward zero and
// return the indefinite integer for NaN or any value outside signed int32.
std::uint32_t truncated_i32_bits(float value) noexcept {
    const std::uint32_t raw = float_bits(value);
    const std::uint32_t fraction = raw & 0x007fffffu;
    const std::uint32_t biased_exponent = (raw >> 23) & 0xffu;
    if (biased_exponent == 0xffu) return 0x80000000u;
    if (biased_exponent < 127u) return 0;
    const std::uint32_t shift = biased_exponent - 127u;
    if (shift > 30u) {
        // -2^31 is the one representable out-of-int32-range value that the
        // native conversion still returns as a valid signed result.
        if ((raw & 0x80000000u) != 0 && biased_exponent == 158u &&
            fraction == 0) {
            return 0x80000000u;
        }
        return 0x80000000u;
    }
    const std::uint32_t mantissa = 0x00800000u | fraction;
    const std::uint32_t magnitude =
        shift <= 23u ? (mantissa >> (23u - shift)) : (mantissa << (shift - 23u));
    if ((raw & 0x80000000u) == 0) {
        return magnitude <= 0x7fffffffu ? magnitude : 0x80000000u;
    }
    return magnitude <= 0x80000000u ? 0u - magnitude : 0x80000000u;
}

}  // namespace

bool summarize_shifted_profile(const float* values,
                               std::size_t count,
                               std::int32_t base_index,
                               std::uint32_t* histogram,
                               ShiftedProfileSummary& summary) noexcept {
    summary = ShiftedProfileSummary{};
    if (values == nullptr || histogram == nullptr ||
        count > static_cast<std::size_t>(0x7fffffff)) {
        return false;
    }
    // The native routine reads values[0] even for an empty profile.
    const float first = values[0];
    if (!finite_bits(float_bits(first))) return false;

    // Work on a private histogram so an unsupported value cannot leave a
    // partial update in caller-owned state.
    std::uint32_t working[256];
    std::memcpy(working, histogram, sizeof(working));
    ShiftedProfileSummary result{};
    result.maximum = first;
    result.maximum_index = base_index;
    for (std::size_t i = 0; i < count; ++i) {
        const float value = values[i];
        if (!finite_bits(float_bits(value))) return false;
        const float shifted = value + 0.5f;
        if (!finite_bits(float_bits(shifted))) return false;
        const std::uint32_t truncated = truncated_i32_bits(shifted);
        if (truncated == 0) continue;
        const float next_sum = result.sum + shifted;
        if (!finite_bits(float_bits(next_sum))) return false;
        result.sum = next_sum;
        if (shifted >= result.maximum) {
            result.maximum = shifted;
            result.maximum_index = signed32_bits(
                static_cast<std::uint32_t>(base_index) +
                static_cast<std::uint32_t>(i));
        }
        const std::uint32_t bin =
            (truncated & 0x80000000u) != 0
                ? 0u
                : (truncated > 255u ? 255u : truncated);
        ++working[bin];
        ++result.nonzero_count;
    }
    std::memcpy(histogram, working, sizeof(working));
    summary = result;
    return true;
}

}  // namespace vibra::portable
