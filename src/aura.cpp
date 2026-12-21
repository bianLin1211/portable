#include "vibra/aura.hpp"

#include <cmath>
#include <limits>

namespace vibra::portable {

bool width_histogram(const AuraLine* rows, std::size_t count,
                     Histogram256& output) noexcept {
    output.fill(0);
    if (rows == nullptr) return count == 0;

    std::array<std::int64_t, 256> accumulators{};
    for (std::size_t y = 0; y < count; ++y) {
        const AuraLine& row = rows[y];
        const std::int32_t widths[2]{row.width_left, row.width_right};
        const std::int32_t colors[2]{row.color_left, row.color_right};
        for (int side = 0; side < 2; ++side) {
            const std::int32_t width = widths[side];
            const std::int32_t color = colors[side];
            if (width < 0) return false;
            if (width == 0) continue;
            if (color < 0 || color > 255) return false;
            accumulators[static_cast<std::size_t>(color)] += width;
            if (accumulators[static_cast<std::size_t>(color)] >
                std::numeric_limits<std::int32_t>::max()) {
                return false;
            }
        }
    }
    for (std::size_t i = 0; i < output.size(); ++i) {
        output[i] = static_cast<std::int32_t>(accumulators[i]);
    }
    return true;
}

float comfort_normal(const std::int32_t* histogram, std::size_t count) noexcept {
    if (histogram == nullptr || count == 0 || count > 256) return 0.0f;

    double sum_y = 0.0;
    double sum_xy = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        if (histogram[i] < 0) return 0.0f;
        if (histogram[i] != 0) {
            const double y = static_cast<double>(histogram[i]);
            sum_y += y;
            sum_xy += static_cast<double>(i) * y;
        }
    }
    if (!(sum_y > 0.0)) return 0.0f;

    const double mean = sum_xy / sum_y;
    double variance_numerator = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        if (histogram[i] != 0) {
            const double dx = static_cast<double>(i) - mean;
            variance_numerator += dx * dx * static_cast<double>(histogram[i]);
        }
    }
    const double deviation = std::sqrt(variance_numerator / sum_y);
    if (!(deviation > 0.0)) return 0.0f;

    constexpr double kPi = 3.14159265358979323846;
    const double normal_scale = (0.5 / kPi) * (0.5 / kPi);
    double fitted[256]{};
    double fitted_sum = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        const double x = (static_cast<double>(i) - mean) / deviation;
        fitted[i] = normal_scale * std::exp(-0.5 * x * x);
        if (histogram[i] != 0) fitted_sum += fitted[i];
    }
    if (!(fitted_sum > 0.0)) return 0.0f;
    const double normalization = fitted_sum / sum_y;

    double error_squared = 0.0;
    double fitted_squared = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        if (histogram[i] != 0) {
            const double residual =
                static_cast<double>(histogram[i]) * normalization - fitted[i];
            error_squared += residual * residual;
            fitted_squared += fitted[i] * fitted[i];
        }
    }
    if (!(fitted_squared > 0.0)) return 0.0f;
    float value = static_cast<float>(1.0 - std::sqrt(error_squared) / std::sqrt(fitted_squared));
    if (value < 0.0f) value = 0.0f;
    if (value > 1.0f) value = 1.0f;
    return value;
}

float anger(const std::int32_t* histogram, std::size_t count) noexcept {
    if (histogram == nullptr || count < 2 || count > 256) return 0.0f;

    std::int64_t sum_h = 0;
    std::int64_t sum_f = 0;
    std::int64_t maximum_h = 0;
    std::int64_t modal_bin = 0;
    std::size_t nonzero = 0;
    for (std::size_t x = 1; x < count; ++x) {
        if (histogram[x] < 0) return 0.0f;
        const std::int64_t h = histogram[x];
        if (h == 0) continue;
        sum_h += h;
        sum_f += h * static_cast<std::int64_t>(x);
        ++nonzero;
        if (h > maximum_h) {
            maximum_h = h;
            modal_bin = static_cast<std::int64_t>(x);
        }
    }
    if (nonzero == 0) return 0.0f;

    const std::int64_t mean = (sum_f + (sum_h >> 1)) / sum_h;
    std::int64_t sum_d = 0;
    for (std::size_t x = 1; x < count; ++x) {
        if (histogram[x] == 0) continue;
        const std::int64_t delta = mean - static_cast<std::int64_t>(x);
        sum_d += delta * delta * histogram[x];
    }
    const float variance = static_cast<float>(sum_d) / static_cast<float>(sum_h);
    const float deviation = std::sqrt(variance);
    return (static_cast<float>(modal_bin) + 4.0f * deviation) / 512.0f;
}

float stress(const AuraLine* rows, std::size_t count) noexcept {
    float sum = 0.0f;
    std::size_t accepted = 0;
    for (std::size_t y = 0; y < count; ++y) {
        const AuraLine& row = rows[y];
        if (row.color_left <= 0 || row.color_right <= 0 ||
            row.width_left <= 0 || row.width_right <= 0) {
            continue;
        }
        const float dc = std::fabs(static_cast<float>(row.color_left - row.color_right) /
                                  static_cast<float>(row.color_left > row.color_right
                                                         ? row.color_left : row.color_right));
        const float ds = std::fabs(static_cast<float>(row.width_left - row.width_right) /
                                  static_cast<float>(row.width_left > row.width_right
                                                         ? row.width_left : row.width_right));
        sum += dc + ds;
        ++accepted;
    }
    if (accepted == 0) return 0.0f;
    const float value = sum / (2.0f * static_cast<float>(accepted));
    return value > 1.0f ? 1.0f : value;
}

float comfort_symmetry(const AuraLine* rows, std::size_t count) noexcept {
    float color_sum = 0.0f;
    float width_sum = 0.0f;
    std::size_t participating = 0;
    for (std::size_t y = 0; y < count; ++y) {
        const AuraLine& row = rows[y];
        if (row.width_left == 0 && row.width_right == 0) continue;
        if (row.width_left == 0 || row.width_right == 0) {
            color_sum += 1.0f;
            width_sum += 1.0f;
        } else {
            const float maximum_width = static_cast<float>(
                row.width_left > row.width_right ? row.width_left : row.width_right);
            if (maximum_width != 0.0f) {
                width_sum += std::fabs(static_cast<float>(row.width_left - row.width_right) /
                                       maximum_width);
            }
            if (row.color_left != row.color_right) {
                color_sum += std::fabs(static_cast<float>(row.color_left - row.color_right)) /
                             255.0f;
            }
        }
        ++participating;
    }
    if (participating == 0) return 0.0f;
    return 1.0f - (color_sum + width_sum) / (2.0f * static_cast<float>(participating));
}

float average_comfort(float comfort_n, float comfort_symmetry_value) noexcept {
    return 0.5f * (comfort_n + comfort_symmetry_value);
}

}  // namespace vibra::portable
