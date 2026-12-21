#include "vibra/aura_front.hpp"

#include <algorithm>
#include <cmath>

namespace vibra::portable {
namespace {

// These helpers make the single-precision rounding points explicit. In
// particular they prevent a compiler from contracting delta*delta+1 into an
// FMA (which would differ by one ulp from the captured native arithmetic).
float mul_f32(float a, float b) noexcept {
    volatile float result = a * b;
    return result;
}

float add_f32(float a, float b) noexcept {
    volatile float result = a + b;
    return result;
}

float sub_f32(float a, float b) noexcept {
    volatile float result = a - b;
    return result;
}

float div_f32(float a, float b) noexcept {
    volatile float result = a / b;
    return result;
}

std::int32_t curve_x(double value) noexcept {
    if (!(value > 0.0)) return 0;
    if (value >= static_cast<double>(kAuraDefaultWidth - 1)) {
        return kAuraDefaultWidth - 1;
    }
    return static_cast<std::int32_t>(value);
}

}  // namespace

bool build_aura_default_640x480(const std::uint16_t* source16,
                                AuraDefaultResult& output) noexcept {
    output = AuraDefaultResult{};
    output.left_extent.fill(-1);
    output.right_extent.fill(-1);
    if (source16 == nullptr) return false;

    constexpr int W = kAuraDefaultWidth;
    constexpr int H = kAuraDefaultHeight;
    constexpr int GW = kAuraGridWidth;
    constexpr int GH = kAuraGridHeight;

    // Native 0x180357150: full-width asymmetric hat boundary. At heights past
    // the pivot it mirrors the already-built boundary around that pivot.
    const float f13 = mul_f32(static_cast<float>(H), 0.25f);
    const float f14 = div_f32(static_cast<float>(H), 3.0f);
    const float half = 0.5f;
    const float pow_exponent = 0.15f;
    const float falloff = 2.5f;
    const int pivot = static_cast<int>(
        mul_f32(add_f32(static_cast<float>(H), f13), half));
    for (int y = 0; y < H; ++y) {
        std::int32_t x = 0;
        if (y > pivot) {
            int index = 2 * pivot - y;
            index = std::max(0, std::min(index, H - 1));
            x = static_cast<std::int32_t>(
                add_f32(static_cast<float>(output.boundary[index].x), half));
        } else {
            float value = div_f32(
                std::fabs(sub_f32(static_cast<float>(y), f13)),
                static_cast<float>(H));
            value = std::pow(value, pow_exponent);
            value = mul_f32(value, f14);
            if (static_cast<float>(y) < f13) value = mul_f32(value, falloff);
            x = static_cast<std::int32_t>(
                add_f32(sub_f32(mul_f32(static_cast<float>(W), half), value), half));
        }
        output.boundary[y] = {x, W - x - 1};
    }

    // Native 0x180354860: area-weighted 60x48 downsample to 0..255 integers.
    // Use 64-bit integer sums; this is exact for every uint16 source value.
    auto& grid = output.grid;
    for (int y = 0; y < GH; ++y) {
        for (int x = 0; x < GW; ++x) {
            const int x0 = W * x / GW;
            const int x1 = W * (x + 1) / GW;
            std::uint64_t sum = 0;
            for (int sy = y * 10; sy < y * 10 + 10; ++sy) {
                for (int sx = x0; sx < x1; ++sx) {
                    sum += source16[sy * W + sx];
                }
            }
            const std::uint64_t area =
                static_cast<std::uint64_t>(10 * (x1 - x0));
            grid[y * GW + x] = static_cast<std::int32_t>(sum * 255u / area);
        }
    }

    // Native 0x180354a80: mask six columns on either side, then apply a
    // global threshold of floor(3*total / (4*48*60)), retaining equality.
    for (int y = 0; y < GH; ++y) {
        for (int x = 0; x < GW; ++x) {
            if (x < 6 || x >= 54) grid[y * GW + x] = 0;
        }
    }
    std::uint64_t total = 0;
    for (std::int32_t value : grid) total += static_cast<std::uint32_t>(value);
    const std::uint64_t threshold = total * 3u / (4u * GH * GW);
    for (std::int32_t& value : grid) {
        if (static_cast<std::uint64_t>(value) < threshold) value = 0;
    }

    // Native 0x180354c00: thin ridges from the unmodified thresholded image.
    // A value is retained only when it is nonzero, not supported on both
    // horizontal sides, and has at least one nonzero four-neighbour.
    std::array<std::int32_t, GW * GH> intermediate{};
    for (int y = 1; y < GH - 1; ++y) {
        for (int x = 1; x < GW - 1; ++x) {
            const int at = y * GW + x;
            if (grid[at] == 0) continue;
            const bool left = grid[at - 1] != 0;
            const bool right = grid[at + 1] != 0;
            const bool up = grid[at - GW] != 0;
            const bool down = grid[at + GW] != 0;
            if (left && right) continue;
            if (!left && !right && !up && !down) continue;
            intermediate[at] = 1;
        }
    }
    grid = intermediate;

    // Native 0x180355390: weighted column center from nonzero cells in
    // columns 3..56. Native uses integer division with rounding by count/2.
    std::int64_t count = 0;
    std::int64_t sum_x = 0;
    for (int y = 0; y < GH; ++y) {
        for (int x = 3; x <= 56; ++x) {
            if (grid[y * GW + x] != 0) {
                ++count;
                sum_x += x;
            }
        }
    }
    std::int32_t center = 0;
    if (count != 0) {
        center = static_cast<std::int32_t>((sum_x + count / 2) / count);
        output.center_column = center;
        output.center_position = static_cast<std::int32_t>(
            W / 120 + (static_cast<std::int64_t>(W) * sum_x) / (count * GW));
    }
    const int radius = center <= GW - 1 - center ? center - 1 : GW - 2 - center;

    // Native 0x180354eb0 mutates the grid in place. The first pass retains
    // left-to-right rising edges; the second pass starts at the center and
    // sees those mutations, overwriting a center pixel already zeroed there.
    // Do not compute both passes independently from the thresholded image.
    for (int y = 0; y < GH; ++y) {
        for (int x = 0; x < GW; ++x) {
            if (radius < 0 || x < center - radius || x > center + radius) {
                grid[y * GW + x] = 0;
            }
        }
        for (int x = 1; x <= center; ++x) {
            const int at = y * GW + x;
            if (grid[at] == 0 || grid[at - 1] != 0) grid[at] = 0;
        }
        for (int x = center; x < GW - 1; ++x) {
            const int at = y * GW + x;
            if (grid[at] == 0 || grid[at + 1] != 0) grid[at] = 0;
        }
    }

    // Native 0x180355640: farthest retained pixel on either side of center,
    // measured from the center column; -1 means no retained pixel that side.
    for (int y = 0; y < GH; ++y) {
        if (center > 0) {
            for (int x = 1; x <= center; ++x) {
                if (grid[y * GW + x] != 0) {
                    output.left_extent[y] = center - x;
                    break;
                }
            }
        }
        for (int x = center; x < GW - 1; ++x) {
            if (grid[y * GW + x] != 0) {
                output.right_extent[y] = x - center;
            }
        }
    }

    // Native 0x180356110: 48 samples spaced ten rows apart, combined with a
    // float32 Gaussian-like inverse-square weight into 480 curve positions.
    for (int y = 0; y < H; ++y) {
        float left_numerator = 0.0f;
        float right_numerator = 0.0f;
        float denominator = 0.0f;
        for (int s = 0; s < GH; ++s) {
            const float delta = static_cast<float>(s * 10 - y);
            const float squared = mul_f32(delta, delta);
            const float weight = add_f32(squared, 1.0f);
            right_numerator = add_f32(
                right_numerator,
                div_f32(static_cast<float>(output.right_extent[s]), weight));
            left_numerator = add_f32(
                left_numerator,
                div_f32(static_cast<float>(output.left_extent[s]), weight));
            denominator = add_f32(denominator, div_f32(1.0f, weight));
        }
        const float mean_left = div_f32(left_numerator, denominator);
        const float mean_right = div_f32(right_numerator, denominator);

        const float left_native = add_f32(
            sub_f32(static_cast<float>(center), mean_left), -1.0f);
        const double left_scaled =
            static_cast<double>(left_native) * 640.0 / 60.0;
        output.left_curve[y] = {curve_x(left_scaled), y};

        const float right_native = add_f32(mean_right, static_cast<float>(center));
        const double right_scaled =
            (static_cast<double>(right_native) + 1.5) * 640.0 / 60.0;
        output.right_curve[y] = {curve_x(right_scaled), y};
    }

    return true;
}

}  // namespace vibra::portable
