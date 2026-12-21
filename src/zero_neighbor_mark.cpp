#include "vibra/zero_neighbor_mark.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace vibra::portable {

bool mark_zero_neighbor_i32(std::int32_t* values,
                            std::int32_t width,
                            std::int32_t height) noexcept {
    if (width < 0 || height < 0) {
        return false;
    }
    if (width != 0 && height > std::numeric_limits<std::int32_t>::max() / width) {
        return false;
    }

    // The product was range-checked above and fits in a signed int32.
    const std::int32_t cell_count = width * height;
    if (cell_count == 0) {
        return true;
    }
    if (values == nullptr) {
        return false;
    }
    if (width < 3 || height < 3) {
        return true;
    }

    // Build the complete read-side snapshot before any caller-visible write.
    // Nothing in the loop below allocates or throws in normal operation.
    std::vector<std::int32_t> snapshot;
    try {
        snapshot.assign(values, values + static_cast<std::size_t>(cell_count));
    } catch (...) {
        return false;
    }

    const std::size_t w = static_cast<std::size_t>(width);
    const std::size_t h = static_cast<std::size_t>(height);
    for (std::size_t y = 1; y + 1 < h; ++y) {
        const std::size_t row = y * w;
        for (std::size_t x = 1; x + 1 < w; ++x) {
            const std::size_t index = row + x;
            if (snapshot[index] != 0) {
                continue;
            }
            if (snapshot[index - 1] != 0 ||
                snapshot[index + 1] != 0 ||
                snapshot[index - w] != 0 ||
                snapshot[index + w] != 0) {
                values[index] = 128;
            }
        }
    }
    return true;
}

}  // namespace vibra::portable
