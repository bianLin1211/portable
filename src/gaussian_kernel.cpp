#include "vibra/gaussian_kernel.hpp"

#include <cmath>
#include <cstring>
#include <limits>

namespace vibra {
namespace {

constexpr double kPiDouble = 0x1.921fb54442d18p+1;

std::uint32_t low32_square(std::int32_t value) noexcept {
    const auto bits = static_cast<std::uint32_t>(value);
    const auto product = static_cast<std::uint64_t>(bits) * bits;
    return static_cast<std::uint32_t>(product);
}

std::int32_t signed32(std::uint32_t bits) noexcept {
    std::int32_t value;
    std::memcpy(&value, &bits, sizeof value);
    return value;
}

}  // namespace

bool gaussian_kernel_weights_2d(float radius, std::int32_t width,
                                std::int32_t height, float* output,
                                std::size_t output_capacity,
                                std::size_t& floats_written) noexcept {
    floats_written = 0;
    if (!output || width <= 0 || height <= 0 || !(radius > 0.0f) ||
        !std::isnormal(radius)) {
        return false;
    }
    const auto count64 =
        static_cast<std::uint64_t>(static_cast<std::uint32_t>(width)) *
        static_cast<std::uint64_t>(static_cast<std::uint32_t>(height));
    if (count64 > static_cast<std::uint64_t>(
                     std::numeric_limits<std::int32_t>::max()) ||
        count64 > static_cast<std::uint64_t>(output_capacity)) {
        return false;
    }

    // Each volatile intermediate forces the single-precision rounding points
    // used by the native addss/mulss/cvtss2sd/mulsd/cvtpd2ps/divss sequence.
    volatile float doubled = radius + radius;
    volatile float two_r_squared = doubled * radius;
    if (!(two_r_squared > 0.0f) || !std::isfinite(two_r_squared) ||
        !std::isnormal(static_cast<float>(two_r_squared))) {
        return false;
    }
    volatile double scaled = static_cast<double>(two_r_squared) * kPiDouble;
    volatile float normalizer = static_cast<float>(scaled);
    if (!(normalizer > 0.0f) || !std::isfinite(normalizer) ||
        !std::isnormal(static_cast<float>(normalizer))) {
        return false;
    }

    const auto count = static_cast<std::size_t>(count64);
    volatile float sum = 0.0f;
    std::size_t index = 0;
    for (std::int32_t row = 0; row < height; ++row) {
        const std::uint32_t row_square = low32_square(row);
        for (std::int32_t column = 0; column < width; ++column) {
            const std::uint32_t distance =
                row_square + low32_square(column);
            const std::uint32_t negative_distance = 0u - distance;
            volatile float numerator =
                static_cast<float>(signed32(negative_distance));
            volatile float quotient = numerator / two_r_squared;
            volatile float exponential = std::exp(quotient);
            volatile float weight = exponential / normalizer;
            output[index++] = weight;
            volatile float next_sum = sum + weight;
            sum = next_sum;
        }
    }

    volatile float total = sum;
    for (std::size_t i = 0; i < count; ++i) {
        volatile float current = output[i];
        volatile float normalized = current / total;
        output[i] = normalized;
    }
    floats_written = count;
    return true;
}

}  // namespace vibra
