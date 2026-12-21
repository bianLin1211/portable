#include "vibra/gaussian_sample.hpp"

#include <cmath>
#include <cstddef>
#include <limits>

namespace vibra {

bool gaussian_weighted_sample(const float *source, std::int32_t width,
                              std::int32_t height, std::int32_t x, std::int32_t y,
                              const float *weights, std::int32_t kernel_width,
                              std::int32_t kernel_height,
                              bool original_minus_sum, float *original_pixel,
                              float &value) noexcept {
    value = 0.0f;
    if (!source || !weights || width <= 0 || height <= 0 || x < 0 || x >= width ||
        y < 0 || y >= height || kernel_width <= 0 || kernel_height <= 0 ||
        kernel_width > width || kernel_height > height || original_pixel == &value) {
        return false;
    }
    const auto width64 = static_cast<std::uint64_t>(width);
    const auto height64 = static_cast<std::uint64_t>(height);
    const auto kw64 = static_cast<std::uint64_t>(kernel_width);
    const auto kh64 = static_cast<std::uint64_t>(kernel_height);
    constexpr std::uint64_t int32_max =
        static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max());
    if (width64 * height64 > int32_max || width64 + kw64 > int32_max ||
        height64 + kh64 > int32_max) {
        return false;
    }

    // Both edges are first pulled into the nonnegative quadrant.  The second
    // clamp slides an oversized remainder back inside the opposite boundary.
    const std::int32_t half_kw = kernel_width / 2;
    const std::int32_t half_kh = kernel_height / 2;
    const std::int32_t nonnegative_left = x > half_kw ? x - half_kw : 0;
    const std::int32_t nonnegative_top = y > half_kh ? y - half_kh : 0;
    const std::int32_t left =
        static_cast<std::int64_t>(nonnegative_left) + kernel_width <= width
            ? nonnegative_left
            : width - kernel_width;
    const std::int32_t top =
        static_cast<std::int64_t>(nonnegative_top) + kernel_height <= height
            ? nonnegative_top
            : height - kernel_height;

    // Volatile intermediates force each native mulss/addss rounding point and
    // prevent contraction into a fused multiply-add on other architectures.
    // The running sum is row-major, starting from positive zero.
    volatile float accumulator = 0.0f;
    std::size_t source_index =
        static_cast<std::size_t>(top) * static_cast<std::size_t>(width) +
        static_cast<std::size_t>(left);
    std::size_t weight_index = 0;
    for (std::int32_t row = 0; row < kernel_height; ++row) {
        for (std::int32_t column = 0; column < kernel_width; ++column) {
            volatile float source_value = source[source_index + static_cast<std::size_t>(column)];
            volatile float weight_value = weights[weight_index];
            volatile float product = source_value * weight_value;
            if (!std::isfinite(static_cast<float>(product))) return false;
            volatile float next = accumulator + product;
            if (!std::isfinite(static_cast<float>(next))) return false;
            accumulator = next;
            ++weight_index;
        }
        source_index += static_cast<std::size_t>(width);
    }

    const std::size_t original_index =
        static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
        static_cast<std::size_t>(x);
    const float original = source[original_index];
    if (!std::isfinite(original)) return false;
    float result;
    if (original_minus_sum) {
        volatile float original_value = original;
        volatile float difference = original_value - accumulator;
        result = difference;
        if (!std::isfinite(result)) return false;
    } else {
        result = accumulator;
    }
    if (original_pixel) *original_pixel = original;
    value = result;
    return true;
}

}  // namespace vibra
