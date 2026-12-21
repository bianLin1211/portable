#include "vibra/threshold_matrix.hpp"

#include <limits>

namespace vibra::portable {

bool threshold_uint32_rows_48x60(std::uint32_t* rows,
                                 std::size_t row_stride_words,
                                 std::uint32_t& threshold) noexcept {
    constexpr std::size_t kRows = 48;
    constexpr std::size_t kColumns = 60;
    constexpr std::size_t kMaxStride =
        static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) /
        kRows;
    threshold = 0;
    if (rows == nullptr || row_stride_words < kColumns ||
        row_stride_words > kMaxStride ||
        row_stride_words >
            std::numeric_limits<std::size_t>::max() /
                (kRows * sizeof(std::uint32_t))) {
        return false;
    }

    // The native six qword clears at offsets 0, 8, 16, 216, 224 and 232 are
    // exactly these twelve uint32 columns.  Only columns 6..53 contribute.
    for (std::size_t row = 0; row < kRows; ++row) {
        std::uint32_t* const values = rows + row * row_stride_words;
        for (std::size_t column = 0; column < 6; ++column) values[column] = 0;
        for (std::size_t column = 54; column < kColumns; ++column) {
            values[column] = 0;
        }
    }

    std::uint32_t sum = 0;
    for (std::size_t row = 0; row < kRows; ++row) {
        const std::uint32_t* const values = rows + row * row_stride_words;
        for (std::size_t column = 6; column < 54; ++column) {
            sum += values[column];
        }
    }

    // Reproduce the native unsigned fixed-point sequence with defined
    // uint32 wraparound.  All shifts are logical because the operands are
    // unsigned.  The result equals floor(((3 * sum) mod 2^32) / 11520).
    const std::uint32_t tripled = sum * 3u;
    const std::uint64_t product =
        static_cast<std::uint64_t>(tripled) * 0x6c16c16du;
    const std::uint32_t high = static_cast<std::uint32_t>(product >> 32);
    const std::uint32_t difference = tripled - high;
    const std::uint32_t combined = (difference >> 1) + high;
    const std::uint32_t cutoff = combined >> 13;

    for (std::size_t row = 0; row < kRows; ++row) {
        std::uint32_t* const values = rows + row * row_stride_words;
        for (std::size_t column = 0; column < kColumns; ++column) {
            if (values[column] < cutoff) values[column] = 0;
        }
    }
    threshold = cutoff;
    return true;
}

}  // namespace vibra::portable
