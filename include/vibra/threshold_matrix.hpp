#pragma once

#include <cstddef>
#include <cstdint>

namespace vibra::portable {

// Arithmetic and data transformation of the V10 ViEngine.dll routine at
// 0x180354a80, examined while following the native Aura code path.  This is a
// caller-owned uint32 matrix leaf, not an Aura row generator and not a claim
// about the higher-level meaning of the values or a complete detection stage.
//
// The native routine treats its pointer as two 64-bit fields: matrix address
// at byte offset 0x30 and signed 32-bit word stride at byte offset 0x40.  It
// operates on 48 rows.  In each row it first clears six 64-bit words at byte
// offsets 0, 8, 16, 0xd8, 0xe0 and 0xe8 (uint32 word columns 0..5 and
// 54..59).  It then sums all first 60 uint32 words of each row with 32-bit
// modular addition, including those cleared words.  Thus only columns 6..53
// of the input contribute to the sum.
//
// Let S be that uint32 sum, T = (S * 3) mod 2^32, and H = floor(T * M / 2^32)
// for M = 0x6c16c16d.  The native threshold is
//     ((((T - H) mod 2^32) >> 1) + H) mod 2^32 >> 13,
// which equals floor(T / 11520) over the uint32 domain.  Every word in
// columns 0..59 whose unsigned value is strictly below this threshold is then
// replaced by zero; equal or larger values remain.  Words in padding columns
// 60..row_stride_words-1 are not read or changed.  The computed threshold is
// exposed through the output parameter even though the native routine only
// returns the transformed matrix.
//
// Supported requests have a non-null rows pointer and a word stride from 60
// through floor(INT32_MAX / 48).  The total 48 * stride words must also be
// representable in size_t.  rows must provide that many naturally aligned
// uint32_t objects, and threshold storage must not overlap rows.  On invalid
// arguments the function returns false, sets threshold to zero, and leaves
// rows unchanged.  Success returns true and writes the computed threshold.
// The helper performs no allocation and uses no global state, SIMD intrinsics,
// host floating point, or byte-order-dependent reinterpretation.
bool threshold_uint32_rows_48x60(std::uint32_t* rows,
                                 std::size_t row_stride_words,
                                 std::uint32_t& threshold) noexcept;

}  // namespace vibra::portable
