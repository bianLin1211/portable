#include "vibra/grid_average.hpp"

#include <cstddef>
#include <limits>

namespace vibra::portable {

bool scaled_block_mean_u16_48x60(const std::uint16_t* input,
                                 std::int32_t width,
                                 std::int32_t height,
                                 std::uint32_t* output) noexcept {
    constexpr std::size_t kRows = 48;
    constexpr std::size_t kColumns = 60;
    constexpr std::uint64_t kMaxCellArea = 65537;
    if (input == nullptr || output == nullptr || width <= 0 || height <= 0) {
        return false;
    }
    const auto columns = static_cast<std::uint64_t>(width);
    const auto rows = static_cast<std::uint64_t>(height);
    constexpr std::uint64_t kIndexLimit =
        static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max());
    if (columns * rows > kIndexLimit) return false;
    const std::uint64_t widest_band = (columns + kColumns - 1) / kColumns;
    const std::uint64_t tallest_band = (rows + kRows - 1) / kRows;
    if (widest_band * tallest_band > kMaxCellArea) return false;

    const auto stride = static_cast<std::size_t>(width);
    for (std::size_t grid_row = 0; grid_row < kRows; ++grid_row) {
        const std::size_t row_begin =
            grid_row * static_cast<std::size_t>(height) / kRows;
        const std::size_t row_end =
            (grid_row + 1) * static_cast<std::size_t>(height) / kRows;
        for (std::size_t grid_column = 0; grid_column < kColumns; ++grid_column) {
            const std::size_t column_begin =
                grid_column * stride / kColumns;
            const std::size_t column_end =
                (grid_column + 1) * stride / kColumns;
            const std::size_t cell_area =
                (row_end - row_begin) * (column_end - column_begin);
            const std::size_t output_index = grid_row * kColumns + grid_column;
            if (cell_area == 0) {
                output[output_index] = 0;
                continue;
            }

            // Within the supported domain the integer sum cannot exceed
            // UINT32_MAX, so this accumulation cannot wrap.  The later
            // multiply by 255 deliberately uses defined uint32_t wraparound.
            std::uint32_t sum = 0;
            for (std::size_t image_row = row_begin; image_row < row_end;
                 ++image_row) {
                const std::uint16_t* const samples =
                    input + image_row * stride + column_begin;
                for (std::size_t i = 0; i < column_end - column_begin; ++i) {
                    sum += samples[i];
                }
            }
            const std::uint32_t numerator = sum * 255u;
            output[output_index] =
                numerator / static_cast<std::uint32_t>(cell_area);
        }
    }
    return true;
}

}  // namespace vibra::portable
