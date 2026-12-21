// Independent implementation of ViEngine.dll virtual address 0x180386630
// (RVA 0x386630) as a pure value leaf. No original DLL code, allocator ABI or
// ScratchObject is used.
#include "vibra/neighbor_pruning.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>

namespace vibra::neighbor_pruning {

bool retain_horizontal_segment_endpoints_u32(std::uint32_t* values,
                                             std::int32_t width,
                                             std::int32_t height) noexcept {
    // Contract validation happens before any allocation or write.
    if (values == nullptr || width <= 0 || height <= 0) return false;

    // Native routine forms n with a 32-bit signed imul.  Compute in 64 bits
    // first; both operands are positive and <= INT32_MAX, so the product fits.
    const std::int64_t w64 = static_cast<std::int64_t>(width);
    const std::int64_t h64 = static_cast<std::int64_t>(height);
    const std::int64_t n64 = w64 * h64;
    if (n64 > static_cast<std::int64_t>(std::numeric_limits<std::int32_t>::max())) return false;

    try {
        const std::size_t w = static_cast<std::size_t>(width);
        const std::size_t h = static_cast<std::size_t>(height);
        const std::size_t n = static_cast<std::size_t>(n64);

        // Private O(N) snapshot.  If allocation throws (bad_alloc, length_error
        // or any implementation failure), no element of values was touched.
        std::vector<std::uint32_t> snapshot(n);
        std::memcpy(snapshot.data(), values, n * sizeof(std::uint32_t));

        // From here on nothing can throw; every write is to values[i] or the
        // local snapshot buffer only.
        for (std::size_t y = 0; y < h; ++y) {
            const std::size_t row = y * w;
            for (std::size_t x = 0; x < w; ++x) {
                const std::size_t i = row + x;
                const std::uint32_t v = snapshot[i];
                std::uint32_t kept = 0u;
                if (v != 0u) {
                    // Short-circuiting avoids reading out of bounds at every
                    // edge; for an in-bounds neighbour only zero vs nonzero is
                    // relevant and the original bits are never altered.
                    const bool right = (x + 1u < w) && snapshot[i + 1u] != 0u;
                    const bool left  = (x > 0u) && snapshot[i - 1u] != 0u;
                    const bool up    = (y > 0u) && snapshot[i - w] != 0u;
                    const bool down  = (y + 1u < h) && snapshot[i + w] != 0u;
                    if ((right && !left) || (!right && (left || up || down))) {
                        kept = v;
                    }
                }
                values[i] = kept;
            }
        }
        return true;
    } catch (...) {
        // Allocation failure of the private snapshot: values is unchanged.
        return false;
    }
}

} // namespace vibra::neighbor_pruning
