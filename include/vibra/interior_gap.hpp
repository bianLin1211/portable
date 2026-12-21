#pragma once

#include <cstdint>

namespace vibra::portable {

// Rebuild the value-level transform at ViEngine.dll virtual address
// 0x180386c50 (RVA 0x386c50). This is an observed integer leaf, not a claim
// about the surrounding caller's image-processing meaning.
//
// On success the positive-count path works in this exact order:
// 1. Let k=count-1. Scan A[k..0] downward for the first nonnegative int32.
//    Its index is a and its saved value is va. With no anchor, a=0, va=-1.
//    Scan B independently in the same way to obtain b and vb.
// 2. In each array separately, for i=anchor-1 down to 0, replace every
//    negative word with the next word to its right. Words above the anchor
//    are untouched. This prefix fill also happens when either scan missed
//    or the anchors are equal; those cases then return without interpolation.
// 3. Otherwise let lo=min(a,b), hi=max(a,b), span=hi-lo>0, and
//    half=floor(span/2). Each saved anchor is nonnegative. For every integer
//    column c from lo through hi, compute in 32-bit arithmetic
//      pa = low32(|c-b| * uint32(va))
//      pb = low32(|c-a| * uint32(vb))
//      u  = low32(pa + pb + half)
//      q  = trunc_toward_zero(signed32(u) / span)
//    If c>a write q to A[c]; if c>b write q to B[c]. The native idiv is
//    signed; a wrapped numerator can therefore make q negative. No clamp
//    or saturation is applied. Saved anchors supply all weights, so earlier
//    stores in this loop do not change later interpolation weights.
// 4. Words outside the prefix fills and the interpolation range are untouched.
//
// count<=0 does not access the pointers; count==INT32_MIN is rejected because
// the native count-1 would overflow into a huge positive index. For positive
// count both arrays must be nonnull, int32-aligned, have count int32 elements,
// and be either disjoint or exactly the same pointer. Partial overlap is not
// part of this safe contract. Nonpositive counts allow null pointers. Failure
// returns false and leaves memory unchanged; success returns true. The leaf
// uses no allocation, mutable global state, SIMD, floating point, or I/O.
bool fill_interpolated_axis_gap_i32(std::int32_t* a, std::int32_t* b,
                                    std::int32_t count) noexcept;

}  // namespace vibra::portable
