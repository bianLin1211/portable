#pragma once

#include <cstdint>

namespace vibra::portable {

// Value-level reconstruction of the scalar leaf at ViEngine.dll virtual address
// 0x180385d20 (RVA 0x385d20).  This is not an exported SDK operation or a
// claim about which higher-level detector selects a center.
//
// `initial` and `iteration` are signed state, not merely hints.  The arithmetic
// is binary32 with round-to-nearest-even after each scalar operation, and
// integer conversion/division truncates toward zero:
//   * iteration > 10 returns initial unchanged.
//   * A negative initial first takes a nonnegative, finite input's sequential
//     weighted index mean sum(i*x[i])/sum(x[i]), adds binary32 0.5 and truncates.
//     If the sum is zero, it uses trunc(count/2).  A negative iteration returns
//     this value immediately; otherwise iteration is incremented once.
//   * A nonnegative index is relaxed at most through iteration 10.  Two blind
//     negative-initial children find the weighted centers of the first
//     `initial` samples and of the suffix beginning at `initial`.  The next
//     index is trunc((right + 1 + left + initial)/2), using the native signed
//     32-bit intermediate.  Equality converges and returns that index.
//
// Supported calls have count in [0, INT32_MAX] and non-null values when count
// is positive.  Except for the immediate iteration > 10 return above, a
// nonnegative initial must not exceed count.  Samples read by the weighted
// pass must be finite and nonnegative.  Every rounded accumulation
// and biased quotient must also remain finite and convertible to an index in
// [0, count]; otherwise false is returned.  These checks describe the portable
// contract; they are not claims about how the native code handles NaN, negative
// samples, out-of-range state, or invalid pointers.
//
// Returns true on success and stores the observed index in `result`.  Returns
// false without changing `result` for an unsupported or invalid call.  The
// input is never modified.  On success `result` must not overlap the input's
// storage.  The implementation is allocation-free and does not change the
// process floating-point environment.
bool weighted_index_center_f32(const float* values, std::int32_t count,
                               std::int32_t initial, std::int32_t iteration,
                               std::int32_t& result) noexcept;

}  // namespace vibra::portable
