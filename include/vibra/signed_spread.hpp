#pragma once

#include <cstddef>
#include <cstdint>

namespace vibra::portable {

// Integer-valued spread statistic of the native V10 ViEngine.dll routine at
// virtual address 0x1803863e0 (RVA 0x3863e0).  This is an arithmetic leaf;
// the name describes only the observed calculation, not which signal or image
// feature its caller measures.
//
// For count positive signed int32 samples, the native routine:
//   * accumulates the sample sum modulo 2^32;
//   * defines mean = idiv32(sum + trunc(count/2), count), where signed idiv
//     truncates toward zero and the addition wraps modulo 2^32;
//   * sums (mean - sample)^2 with every subtraction, multiplication, and
//     addition wrapped to a low 32-bit word;
//   * defines q = idiv32(squared_sum + trunc(count/2), count), again using
//     wraparound addition and signed division toward zero;
//   * if q is negative, follows sqrtf(negative) -> NaN -> cvttss2si and
//     returns the int32 indefinite value INT32_MIN;
//   * otherwise returns cvttss2si(addss(sqrtf(cvtdq2ps(q)), 0.5f)).
//
// The last line uses binary32 round-to-nearest-even for int-to-float and the
// final addition, binary32 sqrtf, and truncation toward zero.  It is not an
// exact real-number standard deviation: wraparound can make q negative (the
// returned INT32_MIN is then a valid native result), and the rounded mean and
// half-up integer conversion are retained as observed.
//
// Portable contract: values must address count int32 samples, with
// 1 <= count <= INT32_MAX.  On success result receives the exact observed
// native value (including INT32_MIN when q is negative) and true is returned.
// A null pointer or a zero / out-of-range count is unsupported by the native
// probe; portable code returns false and sets result to INT32_MIN.  The bool
// therefore distinguishes a supported negative-q result from rejection.
// No allocation, global state, SIMD intrinsic, alignment requirement, or input
// modification is used.  The input and result must not overlap as objects.
bool rounded_signed_spread_i32(const std::int32_t* values,
                               std::size_t count,
                               std::int32_t& result) noexcept;

}  // namespace vibra::portable
