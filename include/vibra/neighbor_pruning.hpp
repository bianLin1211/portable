// Independent value-level leaf reconstructed from ViEngine.dll virtual address
// 0x180386630 (RVA 0x386630). Standard C++17 only: no ViEngine header, DLL,
// Win32 API, allocator ABI or research ScratchObject is part of this interface.
#ifndef VIBRA_NEIGHBOR_PRUNING_HPP
#define VIBRA_NEIGHBOR_PRUNING_HPP

#include <cstdint>

namespace vibra::neighbor_pruning {

// In-place, snapshot-based pruning of a row-major uint32_t matrix.
//
// For every cell i = y*width + x, with v = snapshot[i], and R/L/U/D telling
// whether the in-bounds right/left/up/down neighbour is nonzero (out-of-bounds
// neighbours are false):
//
//     keep v  <=>  v != 0 && ((R && !L) || (!R && (L || U || D)))
//
// Kept cells retain their original 32-bit pattern; all other cells become
// zero.  "Nonzero" is a full-width bitwise test, not a numeric or floating
// point interpretation (0x80000000 and NaN payloads are nonzero).  Neighbours
// are always read from the snapshot taken before any output is written, so
// there is no cascading update, and the result does not depend on iteration
// order.
//
// Supported domain: values != nullptr, width > 0, height > 0 and
// width * height <= INT32_MAX.  values must point to at least width*height
// writable uint32_t elements.  Invalid arguments return false and modify
// nothing.  On success returns true.  If the private O(N) snapshot cannot be
// allocated, all allocation failures are caught and false is returned with
// values unchanged.  No other resource failure is possible after the snapshot
// exists.
//
// The name highlights the horizontal-run effect: a horizontal run keeps only
// its endpoints.  It is not exclusively horizontal: vertical-only nonzero
// runs are kept, 2-column solid blocks are kept entirely, and an isolated
// nonzero is dropped.  This operation is not generally idempotent; call it
// once on the original matrix rather than repeatedly unless that erosion is
// intentionally wanted.
//
// Thread-safety: reentrant and lock-free for distinct values buffers; the
// function has no static mutable state.  Never pass overlapping matrices
// concurrently.
[[nodiscard]] bool retain_horizontal_segment_endpoints_u32(
    std::uint32_t* values, std::int32_t width, std::int32_t height) noexcept;

} // namespace vibra::neighbor_pruning

#endif // VIBRA_NEIGHBOR_PRUNING_HPP
