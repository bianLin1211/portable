#include "vibra/nonzero_rows.hpp"

#include <cstddef>
#include <cstdint>

namespace vibra {
namespace portable {

bool accumulate_nonzero_rows_u32(const std::uint32_t* source,
                                 std::int32_t width,
                                 std::int32_t rows,
                                 std::uint32_t* counts) noexcept {
    if (width <= 0 || rows <= 0) return true;
    if (source == nullptr || counts == nullptr) return false;

    const std::uint64_t elements =
        static_cast<std::uint64_t>(static_cast<std::uint32_t>(width)) *
        static_cast<std::uint64_t>(static_cast<std::uint32_t>(rows));
    if (elements > SIZE_MAX / sizeof(std::uint32_t)) return false;

    for (std::int32_t row = 0; row < rows; ++row) {
        const std::size_t row_base =
            static_cast<std::size_t>(row) * static_cast<std::size_t>(width);
        const std::size_t destination = static_cast<std::size_t>(row);
        for (std::int32_t column = 0; column < width; ++column) {
            const std::size_t at = static_cast<std::size_t>(column);
            if (source[row_base + at] != 0u) {
                counts[destination] = counts[destination] + 1u;
            }
        }
    }
    return true;
}

}  // namespace portable
}  // namespace vibra
