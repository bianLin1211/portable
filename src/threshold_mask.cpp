#include "vibra/threshold_mask.hpp"

#include <cstring>
#include <limits>

namespace vibra {
namespace portable {
namespace {

constexpr std::uint32_t kPositiveZeroBits = 0x00000000u;
constexpr std::uint32_t kMask255Bits = 0x437f0000u;

bool is_binary32_nan(std::uint32_t bits) noexcept {
    return (bits & 0x7f800000u) == 0x7f800000u && (bits & 0x007fffffu) != 0u;
}

std::uint32_t ordered_binary32_key(std::uint32_t bits) noexcept {
    if ((bits & 0x7fffffffu) == 0u) bits = 0u;
    if ((bits & 0x80000000u) != 0u) return ~bits;
    return bits ^ 0x80000000u;
}

std::uint32_t mask_once(std::uint32_t bits, std::uint32_t threshold_key,
                        bool threshold_nan) noexcept {
    if (threshold_nan || is_binary32_nan(bits)) return kPositiveZeroBits;
    return ordered_binary32_key(bits) > threshold_key ? kMask255Bits : kPositiveZeroBits;
}

}  // namespace

bool threshold_f32_gt_mask255_in_place(float* values, std::size_t count,
                                       float threshold) noexcept {
    if (count > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) ||
        (count & 3u) != 0u || (count != 0u && values == nullptr)) {
        return false;
    }
    if (count == 0u) return true;
    std::uint32_t threshold_bits = 0u;
    std::memcpy(&threshold_bits, &threshold, sizeof threshold_bits);
    const bool threshold_nan = is_binary32_nan(threshold_bits);
    const std::uint32_t threshold_key = ordered_binary32_key(threshold_bits);
    for (std::size_t i = 0u; i < count; ++i) {
        std::uint32_t bits = 0u;
        std::memcpy(&bits, values + i, sizeof bits);
        std::uint32_t masked = mask_once(bits, threshold_key, threshold_nan);
        if (i >= 4u) {
            masked = mask_once(masked, threshold_key, threshold_nan);
        }
        std::memcpy(values + i, &masked, sizeof masked);
    }
    return true;
}

}  // namespace portable
}  // namespace vibra
