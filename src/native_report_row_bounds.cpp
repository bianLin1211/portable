#include "vibra/native_report_row_bounds.hpp"

#include <limits>

namespace vibra::portable {

namespace {

std::int32_t wrapping_subtract(std::int32_t left, std::int32_t right) noexcept {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(left) -
                                     static_cast<std::uint32_t>(right));
}

}  // namespace

bool native_report_row_bounds(const std::int32_t* source_left,
                              const std::int32_t* source_right,
                              std::size_t rows,
                              std::int32_t width,
                              std::int32_t center,
                              std::int32_t* output_left,
                              std::int32_t* output_right,
                              std::int32_t& output_center,
                              NativeReportRowLimits& limits) noexcept {
    if (output_left == nullptr || output_right == nullptr ||
        width < 0 || width > std::numeric_limits<std::int32_t>::max() / 2 ||
        rows > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) ||
        (rows != 0 && (source_left == nullptr || source_right == nullptr))) {
        return false;
    }

    // For nonnegative supported width, the native signed (2 * width) / 64 is
    // exactly floor(width / 32). Native stores the input center unchanged.
    const std::int32_t margin = width / 32;
    NativeReportRowLimits candidate{};
    for (std::size_t row = 0; row < rows; ++row) {
        std::int32_t new_left = source_left[row];
        if (wrapping_subtract(center, source_left[row]) < margin) {
            new_left = -1;
        }
        std::int32_t new_right = source_right[row];
        if (wrapping_subtract(source_right[row], center) < margin) {
            new_right = -1;
        }
        output_left[row] = new_left;
        output_right[row] = new_right;
        if (new_left > 0 && new_right > 0 &&
            wrapping_subtract(new_right, new_left) > margin) {
            candidate.last_valid_row = static_cast<std::int32_t>(row);
            if (candidate.first_nonzero_valid_row == 0) {
                candidate.first_nonzero_valid_row = static_cast<std::int32_t>(row);
            }
        }
    }
    output_center = center;
    limits = candidate;
    return true;
}

}  // namespace vibra::portable
