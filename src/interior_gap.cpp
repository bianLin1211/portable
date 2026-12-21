#include "vibra/interior_gap.hpp"

#include <cstdint>
#include <cstring>
#include <limits>

namespace vibra::portable {
namespace {

std::int32_t signed_bits(const std::uint32_t bits) noexcept {
    std::int32_t value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

std::uint32_t distance(const std::int32_t x, const std::int32_t y) noexcept {
    std::int64_t delta = static_cast<std::int64_t>(x) - static_cast<std::int64_t>(y);
    if (delta < 0) delta = -delta;
    return static_cast<std::uint32_t>(delta);
}

void canonical_prefix(std::int32_t* words, const std::int32_t anchor) noexcept {
    for (std::int32_t i = anchor - 1; i >= 0; --i) {
        if (words[i] < 0) words[i] = words[i + 1];
    }
}

bool aligned(const void* pointer) noexcept {
    return reinterpret_cast<std::uintptr_t>(pointer) % alignof(std::int32_t) == 0u;
}

bool valid_range(const void* pointer, const std::uint64_t bytes) noexcept {
    const std::uintptr_t start = reinterpret_cast<std::uintptr_t>(pointer);
    return start <= std::numeric_limits<std::uintptr_t>::max() -
                        static_cast<std::uintptr_t>(bytes - 1u);
}

}  // namespace

bool fill_interpolated_axis_gap_i32(std::int32_t* const a, std::int32_t* const b,
                                    const std::int32_t count) noexcept {
    if (count == std::numeric_limits<std::int32_t>::min()) return false;
    if (count <= 0) return true;
    if (a == nullptr || b == nullptr || !aligned(a) || !aligned(b)) return false;

    const std::uint64_t bytes = static_cast<std::uint64_t>(count) * sizeof(std::int32_t);
    if (bytes > std::numeric_limits<std::size_t>::max() ||
        !valid_range(a, bytes) || !valid_range(b, bytes)) {
        return false;
    }
    if (a != b) {
        const std::uintptr_t a_begin = reinterpret_cast<std::uintptr_t>(a);
        const std::uintptr_t b_begin = reinterpret_cast<std::uintptr_t>(b);
        const std::uintptr_t length = static_cast<std::uintptr_t>(bytes);
        if ((a_begin < b_begin && length > b_begin - a_begin) ||
            (b_begin < a_begin && length > a_begin - b_begin)) {
            return false;
        }
    }

    std::int32_t a_anchor = 0;
    std::int32_t b_anchor = 0;
    std::int32_t a_value = -1;
    std::int32_t b_value = -1;
    for (std::int32_t i = count - 1; i >= 0; --i) {
        if (a[i] >= 0) {
            a_anchor = i;
            a_value = a[i];
            break;
        }
    }
    for (std::int32_t i = count - 1; i >= 0; --i) {
        if (b[i] >= 0) {
            b_anchor = i;
            b_value = b[i];
            break;
        }
    }

    canonical_prefix(a, a_anchor);
    canonical_prefix(b, b_anchor);
    if (a_anchor == b_anchor || a_value < 0 || b_value < 0) return true;

    const std::int32_t low = a_anchor < b_anchor ? a_anchor : b_anchor;
    const std::int32_t high = a_anchor < b_anchor ? b_anchor : a_anchor;
    const std::int32_t span = high - low;
    const std::uint32_t half = static_cast<std::uint32_t>(span / 2);
    const std::uint32_t va = static_cast<std::uint32_t>(a_value);
    const std::uint32_t vb = static_cast<std::uint32_t>(b_value);
    for (std::int32_t column = low; column <= high; ++column) {
        const std::uint32_t pa = distance(column, b_anchor) * va;
        const std::uint32_t pb = distance(column, a_anchor) * vb;
        const std::uint32_t numerator_bits = pa + pb + half;
        const std::int32_t quotient = signed_bits(numerator_bits) / span;
        if (column > a_anchor) a[column] = quotient;
        if (column > b_anchor) b[column] = quotient;
    }
    return true;
}

}  // namespace vibra::portable
