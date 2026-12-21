#include "vibra/native_contour_bounds.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace vibra::portable {

bool generate_native_contour_mode0_rect(
    std::int32_t width, std::int32_t height, std::int32_t* left_pairs,
    std::int32_t* right_pairs, std::int32_t& center) noexcept {
    if (width < 1 || width > 64 || height < 1 || height > 64 ||
        (width == 64 && height == 64) ||
        left_pairs == nullptr || right_pairs == nullptr) {
        return false;
    }
    center = width / 2;
    for (std::int32_t row = 0; row < height; ++row) {
        left_pairs[2 * row] = 1;
        left_pairs[2 * row + 1] = row;
        right_pairs[2 * row] = width - 1;
        right_pairs[2 * row + 1] = row;
    }
    return true;
}

bool generate_native_contour_mode5_arcs(
    std::int32_t width, std::int32_t height, std::int32_t* left_pairs,
    std::int32_t* right_pairs, std::int32_t& center) noexcept {
    if (width < 1 || height < 1 || left_pairs == nullptr ||
        right_pairs == nullptr) {
        return false;
    }
    constexpr float kRadiusScale = 0.4000000059604645f;  // 0x3ecccccd
    constexpr float kHalf = 0.5f;
    center = width / 2;
    const std::int32_t extent = std::min(width, height);
    const float radius = static_cast<float>(extent) * kRadiusScale;
    const std::int32_t half_height = height / 2;
    for (std::int32_t row = 0; row < height; ++row) {
        left_pairs[2 * row + 1] = row;
        right_pairs[2 * row + 1] = row;
        const double difference =
            std::fabs(static_cast<double>(row - half_height));
        const float normalized =
            static_cast<float>(difference / static_cast<double>(radius));
        std::int32_t offset = 0;
        if (normalized <= 1.0f) {
            const volatile float squared = normalized * normalized;
            const volatile float complement = 1.0f - squared;
            const float root = std::sqrt(complement);
            const volatile float product = root * radius;
            const volatile float rounded = product + kHalf;
            offset = static_cast<std::int32_t>(rounded);
        }
        if (offset == 0) {
            left_pairs[2 * row] = center;
            right_pairs[2 * row] = center;
        } else {
            left_pairs[2 * row] = center - offset;
            right_pairs[2 * row] = center + offset;
        }
    }
    return true;
}

bool generate_native_vertical_pairs(
    std::int32_t width, std::int32_t height, std::int32_t* pairs) noexcept {
    if (width < 1 || height < 1 || pairs == nullptr) return false;
    if (width < 64 || height < 64) {
        for (std::int32_t row = 0; row < height; ++row) {
            pairs[2 * row] = 1;
            pairs[2 * row + 1] = width - 1;
        }
        return true;
    }

    constexpr float kHalf = 0.5f;
    constexpr float kQuarter = 0.25f;
    constexpr float kThirdDivisor = 3.0f;
    constexpr float kExponent = 0.15000000596046448f;  // 0x3e19999a
    constexpr float kUpperScale = 2.5f;
    const volatile float height_f = static_cast<float>(height);
    const volatile float width_f = static_cast<float>(width);
    const volatile float quarter_height = height_f * kQuarter;
    const volatile float sum = height_f + quarter_height;
    const volatile float join_position = sum * kHalf;
    const std::int32_t join_row = static_cast<std::int32_t>(join_position);
    const volatile float third_height = height_f / kThirdDivisor;
    for (std::int32_t row = 0; row < height; ++row) {
        std::int32_t left = 0;
        if (row <= join_row) {
            const volatile float row_f = static_cast<float>(row);
            volatile float normalized =
                static_cast<float>(row_f - quarter_height) / height_f;
            normalized = std::fabs(static_cast<float>(normalized));
            volatile float raised = std::pow(static_cast<float>(normalized), kExponent);
            raised = std::fabs(raised);
            volatile float amount = raised * third_height;
            if (!(quarter_height <= row_f)) amount *= kUpperScale;
            const volatile float half_width = width_f * kHalf;
            const volatile float raw_left = half_width - amount;
            const volatile float rounded = raw_left + kHalf;
            left = static_cast<std::int32_t>(rounded);
        } else {
            std::int32_t source_row = 2 * join_row - row;
            if (source_row < 0) source_row = 0;
            if (source_row > height - 1) source_row = height - 1;
            const volatile float previous = static_cast<float>(pairs[2 * source_row]);
            const volatile float rounded = previous + kHalf;
            left = static_cast<std::int32_t>(rounded);
        }
        pairs[2 * row] = left;
        pairs[2 * row + 1] = width - left - 1;
    }
    return true;
}

bool generate_native_contour_mode0_small(
    std::int32_t width, std::int32_t height, std::int32_t* left_pairs,
    std::int32_t* right_pairs, std::int32_t& center) noexcept {
    if (width < 1 || width > 64 || height < 1 || height > 64 ||
        left_pairs == nullptr || right_pairs == nullptr) {
        return false;
    }
    if (!generate_native_vertical_pairs(width, height, right_pairs)) return false;
    for (std::int32_t row = 0; row < height; ++row) {
        const std::int32_t raw_left = right_pairs[2 * row];
        const std::int32_t raw_right = right_pairs[2 * row + 1];
        left_pairs[2 * row] = raw_left;
        left_pairs[2 * row + 1] = row;
        right_pairs[2 * row] = raw_right;
        right_pairs[2 * row + 1] = row;
    }
    center = width / 2;
    return true;
}

bool generate_native_contour_mode3_mask(
    std::int32_t width, std::int32_t height, const std::int16_t* mask,
    std::int32_t* left_pairs, std::int32_t* right_pairs,
    std::int32_t& center) noexcept {
    if (width < 1 || height < 1 || mask == nullptr || left_pairs == nullptr ||
        right_pairs == nullptr) {
        return false;
    }
    for (std::int32_t row = 0; row < height; ++row) {
        const std::size_t base =
            static_cast<std::size_t>(row) * static_cast<std::size_t>(width);
        std::int32_t left = -1;
        std::int32_t right = -1;
        for (std::int32_t column = 2; column < width; ++column) {
            if (mask[base + static_cast<std::size_t>(column)] != 0) {
                left = column - 3;
                break;
            }
        }
        for (std::int32_t column = width - 3; column > 1; --column) {
            if (mask[base + static_cast<std::size_t>(column)] != 0) {
                right = column + 3;
                break;
            }
        }
        left_pairs[2 * row] = left;
        right_pairs[2 * row] = right;
        left_pairs[2 * row + 1] = row;
        right_pairs[2 * row + 1] = row;
    }
    center = width / 2;
    for (std::int32_t row = 0; row < height; ++row) {
        if (left_pairs[2 * row] == -1 || left_pairs[2 * row] > center) {
            left_pairs[2 * row] = center;
        }
        if (right_pairs[2 * row] == -1 || right_pairs[2 * row] < center) {
            right_pairs[2 * row] = center;
        }
    }
    return true;
}

bool generate_native_contour_tracked_rect(
    std::int32_t width, std::int32_t height, std::int32_t mode,
    std::int32_t slot, const std::uint8_t* active_slots,
    const NativeContourTrackedRect* rectangles, std::int32_t* left_pairs,
    std::int32_t* right_pairs, std::int32_t& center) noexcept {
    constexpr std::int32_t kMaxExtent = 32768;
    constexpr std::int32_t kMaxCoordinate = 32767;
    if (width < 1 || width > kMaxExtent || height < 1 ||
        height > kMaxExtent || (mode != 2 && mode != 4) || slot < 0 ||
        slot >= static_cast<std::int32_t>(kNativeContourTrackerSlotCount) ||
        active_slots == nullptr || rectangles == nullptr ||
        left_pairs == nullptr || right_pairs == nullptr) {
        return false;
    }

    bool any_active = false;
    for (std::size_t i = 0; i < kNativeContourTrackerSlotCount; ++i) {
        if (active_slots[i] != 0) any_active = true;
    }
    if (!any_active || (mode == 2 && slot != 0)) {
        center = width / 2;
        for (std::int32_t row = 0; row < height; ++row) {
            left_pairs[2 * row] = center;
            left_pairs[2 * row + 1] = row;
            right_pairs[2 * row] = center;
            right_pairs[2 * row + 1] = row;
        }
        return true;
    }

    const auto in_domain = [=](const NativeContourTrackedRect& r) {
        return r.x0 >= 0 && r.x0 <= kMaxCoordinate && r.y0 >= 0 &&
               r.y0 <= kMaxCoordinate && r.x1 >= 0 && r.x1 <= kMaxCoordinate &&
               r.y1 >= 0 && r.y1 <= kMaxCoordinate;
    };
    NativeContourTrackedRect rect{0, 0, 0, 0};
    if (mode == 2) {
        std::int32_t best_area = -1;
        for (std::size_t i = 0; i < kNativeContourTrackerSlotCount; ++i) {
            if (active_slots[i] == 0) continue;
            const NativeContourTrackedRect& candidate = rectangles[i];
            if (!in_domain(candidate)) return false;
            const std::int32_t area = (candidate.y1 - candidate.y0) *
                                      (candidate.x1 - candidate.x0);
            if (best_area < area || best_area < 0) {
                rect = candidate;
                best_area = area;
            }
        }
    } else if (active_slots[slot] != 0) {
        rect = rectangles[slot];
        if (!in_domain(rect)) return false;
    }

    const std::int32_t horizontal_center = (rect.x0 + rect.x1) / 2;
    const std::int32_t vertical_center = (rect.y0 + rect.y1) / 2;
    const std::int32_t horizontal_radius = (rect.x1 - rect.x0) / 2;
    const float radius_f = static_cast<float>(horizontal_radius);
    for (std::int32_t row = 0; row < height; ++row) {
        std::int32_t left = horizontal_center;
        std::int32_t right = horizontal_center;
        const std::int32_t delta = row - vertical_center;
        const std::int32_t magnitude = delta < 0 ? -delta : delta;
        if (magnitude < horizontal_radius) {
            const float radial_squared = radius_f * radius_f;
            const float vertical_squared = static_cast<float>(delta * delta);
            const float root = std::sqrt(radial_squared - vertical_squared);
            const std::int32_t offset = static_cast<std::int32_t>(root + 0.5f);
            left = horizontal_center - offset;
            right = horizontal_center + offset;
            if (left < 0) left = 0;
            if (right > width - 1) right = width - 1;
        }
        left_pairs[2 * row] = left;
        left_pairs[2 * row + 1] = row;
        right_pairs[2 * row] = right;
        right_pairs[2 * row + 1] = row;
    }
    center = horizontal_center;
    return true;
}

}  // namespace vibra::portable
