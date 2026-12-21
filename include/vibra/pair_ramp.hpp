#pragma once

#include <cstdint>

namespace vibra::portable {

// Rebuild the observed signed-integer table leaf at ViEngine.dll virtual
// address 0x180386b70 (RVA 0x386b70). This value-level reconstruction makes
// no claim about how a caller consumes the table or whether the table is a
// complete image-processing stage.
//
// Parameters are (output, values, output_count, value_count), all counts
// signed int32. The native algorithm is:
// 1. If output_count>0, memset the first output_count int32 words to 0xff.
//    This initializes them to -1. Nonpositive output_count stores nothing.
// 2. If value_count<=1, return. Otherwise, for each i=1..value_count-1, take
//    adjacent signed values a=values[i-1], b=values[i]. If either is negative,
//    skip this pair.
// 3. Let start=8*(i-1). If start>=output_count, skip. Otherwise, for
//    j=0..8 while start+j<output_count, store at output[start+j]
//      low32((8-j)*a + j*b + 4).
//    The multiply/add stores are unsigned 32-bit modular arithmetic. Outputs
//    are bit patterns written as int32, not clamped or saturated; negative
//    results are observable when the nonnegative inputs overflow.
// 4. A later pair starts at the previous pair's final index and overwrites
//    that boundary. Negative pairs leave earlier stores intact. Words in
//    [0,output_count) that were never stored remain -1.
//
// Supported domain for this safe port:
// - output_count is any int32 when nonpositive (no output access), or
//   1..536870911 when positive. The upper bound keeps the byte extent within
//   a signed 32-bit value on this target family.
// - value_count is any int32 <=1 (values is not accessed), or
//   2..268435456. Above that, the native index arithmetic is outside this
//   reconstruction's verified domain.
// - For value_count>1, values must be nonnull, int32-aligned, and readable
//   for value_count words. For positive output_count, output must also be
//   nonnull and int32-aligned for output_count words. When both are accessed,
//   their storage ranges must be disjoint; overlapping input/output feedback
//   is deliberately outside this API.
//
// Returns true after a valid call. On failure returns false and leaves the
// output storage unchanged. No allocation, global mutable state, SIMD,
// floating point, byte-order reinterpretation, or I/O is used.
bool fill_nonnegative_pair_ramp_i32(std::int32_t* output,
                                    const std::int32_t* values,
                                    std::int32_t output_count,
                                    std::int32_t value_count) noexcept;

}  // namespace vibra::portable
