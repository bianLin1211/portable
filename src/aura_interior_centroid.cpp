#include "vibra/aura_interior_centroid.hpp"

#include <limits>

namespace vibra::portable {
namespace {

constexpr std::size_t kRows = 48;
constexpr std::size_t kFirstColumn = 3;
constexpr std::size_t kLastColumn = 56;
constexpr std::size_t kMinimumStride = 57;

bool overlaps_storage(const void* pointer, std::uintptr_t start,
                      std::uintptr_t byte_count) noexcept {
    if (pointer == nullptr) return false;
    const std::uintptr_t address = reinterpret_cast<std::uintptr_t>(pointer);
    return address >= start && address - start < byte_count;
}

}  // namespace

bool aura_interior_column_centroid_u32(
    const std::uint32_t* grid,
    std::size_t row_stride_words,
    std::int32_t source_width,
    std::int32_t* rounded_column,
    std::int32_t* scaled_out) noexcept {
    if (grid == nullptr || rounded_column == nullptr || source_width < 0) {
        return false;
    }
    if (row_stride_words < kMinimumStride ||
        row_stride_words > static_cast<std::size_t>(
                                std::numeric_limits<std::int32_t>::max())) {
        return false;
    }
    if (row_stride_words >
        std::numeric_limits<std::size_t>::max() / sizeof(std::uint32_t) / kRows) {
        return false;
    }

    const std::size_t storage_bytes =
        kRows * row_stride_words * sizeof(std::uint32_t);
    const std::uintptr_t start = reinterpret_cast<std::uintptr_t>(grid);
    if (storage_bytes >
        std::numeric_limits<std::uintptr_t>::max() - start) {
        return false;
    }
    if (overlaps_storage(rounded_column, start, storage_bytes) ||
        (scaled_out != nullptr &&
         (scaled_out == rounded_column ||
          overlaps_storage(scaled_out, start, storage_bytes)))) {
        return false;
    }

    std::uint32_t nonzero_count = 0;
    std::uint32_t column_sum = 0;
    for (std::size_t row = 0; row < kRows; ++row) {
        const std::uint32_t* const cells = grid + row * row_stride_words;
        for (std::size_t column = kFirstColumn;
             column <= kLastColumn; ++column) {
            if (cells[column] != 0u) {
                ++nonzero_count;
                column_sum += static_cast<std::uint32_t>(column);
            }
        }
    }

    std::int32_t rounded = 0;
    std::uint64_t scaled = 0;
    if (nonzero_count != 0u) {
        rounded = static_cast<std::int32_t>(
            (static_cast<std::uint64_t>(column_sum) + nonzero_count / 2u) /
            nonzero_count);
        if (scaled_out != nullptr) {
            const std::uint64_t width = static_cast<std::uint32_t>(source_width);
            const std::uint64_t numerator = width * column_sum;
            if (numerator >
                static_cast<std::uint64_t>(
                    std::numeric_limits<std::int32_t>::max())) {
                return false;
            }
            const std::uint64_t denominator =
                60u * static_cast<std::uint64_t>(nonzero_count);
            scaled = numerator / denominator +
                     static_cast<std::uint64_t>(source_width) / 120u;
            if (scaled >
                static_cast<std::uint64_t>(
                    std::numeric_limits<std::int32_t>::max())) {
                return false;
            }
        }
    }

    *rounded_column = rounded;
    if (scaled_out != nullptr) {
        *scaled_out = static_cast<std::int32_t>(scaled);
    }
    return true;
}

}  // namespace vibra::portable
