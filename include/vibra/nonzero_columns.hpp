#pragma once

#include <cstdint>

namespace vibra::portable {

// Native ViEngine.dll RVA 0x180386280 value-level leaf.  The source is a
// tightly packed width-by-height matrix of uint32 words, in row-major order.
// `counts` addresses a one-dimensional array of `width` uint32 counters.
//
// For each source row from top to bottom and each column from left to right:
// if that source word is nonzero (including 0x80000000), add one to the
// counter at the same column, modulo 2^32.  A zero source word contributes
// nothing.  Counters keep their incoming values and are not cleared first.
// The signedness of a nonzero source word is irrelevant; only its all-zero bit
// pattern is ignored.
//
// The two storage regions may intentionally overlap.  Both reads and updates
// observe the same words in the iteration order above, so a counter update
// may change a source word that will be read by a later row or column.  The
// portable scalar loop preserves that behavior.  Native width>=8 calls use
// eight-lane vector blocks only when the counters and the current source row
// are disjoint; overlapping calls and tails take its scalar path.  The native
// wrapper selects those paths, but for valid storage they have the same
// sequential word-level result, including unsigned wraparound.
//
// This is a value-level numerical leaf, not a claim about frame or Aura
// semantics.  No allocation or global state is used.
//
// If width <= 0 or height <= 0, returns true without reading or writing any
// element; either pointer may then be null.  For positive dimensions both
// pointers must be non-null and the source element count width*height must be
// addressable in size_t.  Otherwise returns false without modifying any
// output word.  On success returns true.  The caller must provide readable
// source storage and writable `width`-word counter storage (possibly aliased);
// the routine itself does not allocate or range-check the caller's objects.
bool accumulate_nonzero_columns_u32(const std::uint32_t* source,
                                    std::int32_t width,
                                    std::int32_t height,
                                    std::uint32_t* counts) noexcept;

}  // namespace vibra::portable
