#pragma once

#include <cstdint>

namespace vibra::portable {

// Native ViEngine.dll RVA 0x386390 value-level leaf.  The source is a
// tightly packed width-by-rows matrix of uint32 words, in row-major order.
// `counts` addresses one uint32 counter per source row.
//
// For each source row from top to bottom, repeatedly update counts[row] by
// adding one for every nonzero source word in that row, modulo 2^32.  A zero
// source word contributes nothing.  Counters retain their incoming values.
// Only the all-zero bit pattern is ignored; 0x80000000 is nonzero.
//
// The two storage regions may intentionally overlap.  Both loads and stores
// observe the same words in this sequential order: every nonzero source
// increments the same current-row counter, and such an update may change a
// source word that is read later.  This is native ViEngine.dll's scalar loop
// behavior, not an immutable-input histogram.
//
// This is a value-level statistical leaf, not a claim about upper-level frame
// or Aura semantics.  No allocation, global state, SIMD, or floating point is
// used.
//
// If width <= 0 or rows <= 0, returns true without reading or writing any
// element; either pointer may then be null.  For positive dimensions both
// pointers must be non-null and the source element count width*rows must be
// addressable in size_t.  Otherwise returns false without modifying any
// output word.  On success returns true.  The caller must provide readable
// source storage and writable `rows`-word counter storage (possibly aliased);
// the routine itself does not allocate or range-check caller objects.
bool accumulate_nonzero_rows_u32(const std::uint32_t* source,
                                 std::int32_t width,
                                 std::int32_t rows,
                                 std::uint32_t* counts) noexcept;

}  // namespace vibra::portable
