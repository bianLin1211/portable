#include "vibra/signed_spread.hpp"

#include <cmath>
#include <cstring>
#include <limits>

namespace vibra::portable {
namespace {

std::uint32_t unsigned_bits(std::int32_t value) noexcept {
    std::uint32_t bits;
    std::memcpy(&bits, &value, sizeof bits);
    return bits;
}

std::int64_t signed_word(std::uint32_t bits) noexcept {
    return bits < 0x80000000u ? static_cast<std::int64_t>(bits)
                              : static_cast<std::int64_t>(bits) - 0x100000000ll;
}

std::int64_t divide_toward_zero(std::uint32_t bits, std::uint32_t positive_count) noexcept {
    return signed_word(bits) / static_cast<std::int64_t>(positive_count);
}

}  // namespace

bool rounded_signed_spread_i32(const std::int32_t* values,
                               std::size_t count,
                               std::int32_t& result) noexcept {
    result = (std::numeric_limits<std::int32_t>::min)();
    if (values == nullptr || count == 0u ||
        count > static_cast<std::size_t>((std::numeric_limits<std::int32_t>::max)())) {
        return false;
    }
    const std::uint32_t samples = static_cast<std::uint32_t>(count);
    const std::uint32_t half = samples / 2u;

    std::uint32_t sum_word = 0u;
    for (std::size_t i = 0u; i < count; ++i) {
        sum_word += unsigned_bits(values[i]);
    }
    const std::int32_t mean =
        static_cast<std::int32_t>(divide_toward_zero(sum_word + half, samples));

    std::uint32_t squared_sum = 0u;
    const std::uint32_t mean_bits = unsigned_bits(mean);
    for (std::size_t i = 0u; i < count; ++i) {
        const std::uint32_t delta = mean_bits - unsigned_bits(values[i]);
        squared_sum += delta * delta;
    }

    const std::uint32_t variance_numerator = squared_sum + half;
    const std::int64_t quotient = divide_toward_zero(variance_numerator, samples);
    if (quotient < 0) {
        // The native cvtdq2ps/sqrtf path produces NaN and cvttss2si yields the
        // integer indefinite value.  q is at least INT32_MIN here.
        result = (std::numeric_limits<std::int32_t>::min)();
        return true;
    }

    // These volatile stores pin each binary32 rounding step (including the
    // float addition of 0.5f) independently of expression re-association.
    volatile float converted = static_cast<float>(static_cast<std::int32_t>(quotient));
    volatile float root = std::sqrt(static_cast<float>(converted));
    volatile float biased = static_cast<float>(static_cast<float>(root) + 0.5f);
    result = static_cast<std::int32_t>(static_cast<float>(biased));
    return true;
}

}  // namespace vibra::portable
