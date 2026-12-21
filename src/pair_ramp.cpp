#include "vibra/pair_ramp.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <limits>

namespace vibra::portable {
namespace {

constexpr std::int32_t kMaxOutputWords =
    (std::numeric_limits<std::int32_t>::max)() / 4;
constexpr std::int32_t kMaxValues = 268435456;

bool aligned(const void* pointer) noexcept {
    return reinterpret_cast<std::uintptr_t>(pointer) % alignof(std::int32_t) == 0u;
}

bool valid_range(const void* pointer, const std::uint64_t bytes) noexcept {
    const std::uintptr_t start = reinterpret_cast<std::uintptr_t>(pointer);
    return start <= std::numeric_limits<std::uintptr_t>::max() -
                        static_cast<std::uintptr_t>(bytes - 1u);
}

bool ranges_overlap(const void* first, const std::uint64_t first_bytes,
                    const void* second, const std::uint64_t second_bytes) noexcept {
    const std::uintptr_t a = reinterpret_cast<std::uintptr_t>(first);
    const std::uintptr_t b = reinterpret_cast<std::uintptr_t>(second);
    if (a <= b) {
        return static_cast<std::uintptr_t>(first_bytes) > b - a;
    }
    return static_cast<std::uintptr_t>(second_bytes) > a - b;
}

std::uint32_t unsigned_bits(const std::int32_t value) noexcept {
    std::uint32_t bits;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

std::int32_t signed_bits(const std::uint32_t bits) noexcept {
    std::int32_t value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

}  // namespace

bool fill_nonnegative_pair_ramp_i32(std::int32_t* const output,
                                    const std::int32_t* const values,
                                    const std::int32_t output_count,
                                    const std::int32_t value_count) noexcept {
    if (output_count > kMaxOutputWords ||
        value_count > kMaxValues) {
        return false;
    }
    if (value_count > 1 &&
        (values == nullptr || !aligned(values))) {
        return false;
    }
    if (output_count <= 0) return true;
    if (output == nullptr || !aligned(output)) return false;

    const std::uint64_t output_bytes =
        static_cast<std::uint64_t>(output_count) * sizeof(std::int32_t);
    if (output_bytes > std::numeric_limits<std::size_t>::max() ||
        !valid_range(output, output_bytes)) {
        return false;
    }
    if (value_count > 1) {
        const std::uint64_t input_bytes =
            static_cast<std::uint64_t>(value_count) * sizeof(std::int32_t);
        if (input_bytes > std::numeric_limits<std::size_t>::max() ||
            !valid_range(values, input_bytes) ||
            ranges_overlap(output, output_bytes, values, input_bytes)) {
            return false;
        }
    }

    for (std::int32_t i = 0; i < output_count; ++i) output[i] = -1;
    if (value_count <= 1) return true;

    for (std::int32_t i = 1; i < value_count; ++i) {
        const std::int32_t a = values[i - 1];
        const std::int32_t b = values[i];
        if (a < 0 || b < 0) continue;
        const std::int64_t start = static_cast<std::int64_t>(i - 1) * 8;
        if (start >= output_count) break;
        const std::int64_t segment_end = static_cast<std::int64_t>(i) * 8;
        const std::uint32_t ua = static_cast<std::uint32_t>(a);
        const std::uint32_t ub = static_cast<std::uint32_t>(b);
        for (std::int64_t at = start; at <= segment_end && at < output_count; ++at) {
            const std::uint32_t j = static_cast<std::uint32_t>(at - start);
            const std::uint32_t word = (8u - j) * ua + j * ub + 4u;
            output[at] = signed_bits(word);
        }
    }
    return true;
}

}  // namespace vibra::portable
