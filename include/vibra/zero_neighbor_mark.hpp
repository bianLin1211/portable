#pragma once

#include <cstdint>

namespace vibra::portable {

// Value-level reconstruction of ViEngine.dll virtual address 0x1803867d0
// (RVA 0x3867d0). Mark an interior zero-valued int32 cell with 128 when at
// least one of its four orthogonal neighbors is nonzero in the pre-call
// snapshot.
//
// Contract:
//   * width and height must be nonnegative, their product must fit in int32,
//     and values must be nonnull when the product is positive.
//   * Invalid arguments return false without modifying memory.
//   * Zero-sized or narrower/taller-than-three inputs return true unchanged.
//   * Success uses a private snapshot. Original nonzero cells and the outer
//     border are never written; only zero cells with a nonzero four-neighbor
//     in the snapshot become 128. One call does not cascade.
//   * Allocation failure returns false before any caller-visible write.
//   * Temporary storage is O(width * height); no ownership is retained.
bool mark_zero_neighbor_i32(std::int32_t* values,
                            std::int32_t width,
                            std::int32_t height) noexcept;

}  // namespace vibra::portable
