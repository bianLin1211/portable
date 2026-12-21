#pragma once

#include <cstdint>

namespace vibra::portable {

// Value-level reconstruction of ViEngine.dll virtual address 0x180386de0
// (RVA 0x386de0). The native routine materializes a temporary and copies it
// back; this in-place API reproduces its values without allocation.
//
// For each original element i at radius 3, inspect the closed window
// [max(0, i - 3), min(count - 1, i + 3)] in increasing index order. Ignore
// elements whose int32 bit pattern is negative. Add the remaining bit
// patterns into a uint32 sum (wrapping modulo 2^32), counting valid elements.
// If none are valid, write -1 (0xffffffff). Otherwise interpret the wrapped
// sum as signed int32 and divide it toward zero by the positive valid count.
// Each output observes the original snapshot; outputs never participate in
// later windows. Negative wrapped sums are divided normally, not saturated.
//
// values must contain count aligned int32 elements. count==0 succeeds even for
// a null pointer and does not write. Positive count requires a valid mutable
// array. Negative counts and null with positive count return false and leave
// storage unchanged. On success the entire array is replaced with the result
// and true is returned. No allocation, persistent state, floating point, SIMD,
// or exception is used. This leaf is not a claim about higher-level filters.
bool centered_nonnegative_mean_i32(std::int32_t* values, std::int32_t count) noexcept;

}  // namespace vibra::portable
