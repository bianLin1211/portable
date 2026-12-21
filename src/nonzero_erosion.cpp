#include "vibra/nonzero_erosion.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <new>

namespace vibra::portable {

bool erase_nonzero_with_zero_neighbor_i32(std::int32_t* values,
                                          std::int32_t width,
                                          std::int32_t height) noexcept {
    if (width < 0 || height < 0) return false;

    // Both dimensions are nonnegative int32_t values, so their product fits
    // in uint64_t. Keep the native 32-bit element-count limit explicit before
    // converting to a host size or allocating anything.
    const std::uint64_t columns = static_cast<std::uint64_t>(width);
    const std::uint64_t rows = static_cast<std::uint64_t>(height);
    const std::uint64_t count = columns * rows;
    if (count > static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())) {
        return false;
    }

    // A zero-sized shape is valid even when the caller has no buffer. For any
    // positive element count the pointer is part of the contract, including
    // thin matrices for which no snapshot is ultimately needed.
    if (count == 0) return true;
    if (values == nullptr) return false;
    if (width < 3 || height < 3) return true;

    // On a 32-bit host the largest in-contract element count may not be
    // representable as a byte size or array count. That is an allocation
    // impossibility, reported before touching values.
    if (count > static_cast<std::uint64_t>(
                    std::numeric_limits<std::size_t>::max() / sizeof(std::int32_t))) {
        return false;
    }
    const std::size_t n = static_cast<std::size_t>(count);
    const std::size_t bytes = n * sizeof(std::int32_t);

    std::unique_ptr<std::int32_t[]> snapshot;
    try {
        // The array consists only of trivial int32_t values. The nothrow form
        // reports ordinary allocation failure as a null pointer; the catch is
        // a defensive boundary for any conforming replacement allocator.
        snapshot.reset(new (std::nothrow) std::int32_t[n]);
    } catch (...) {
        return false;
    }
    if (!snapshot) return false;
    std::memcpy(snapshot.get(), values, bytes);

    const std::size_t w = static_cast<std::size_t>(width);
    const std::size_t h = static_cast<std::size_t>(height);
    for (std::size_t row = 1; row + 1 < h; ++row) {
        const std::size_t base = row * w;
        for (std::size_t column = 1; column + 1 < w; ++column) {
            const std::size_t k = base + column;
            if (snapshot[k] != 0 &&
                (snapshot[k - 1] == 0 || snapshot[k + 1] == 0 ||
                 snapshot[k - w] == 0 || snapshot[k + w] == 0)) {
                values[k] = 0;
            }
        }
    }
    return true;
}

}  // namespace vibra::portable
