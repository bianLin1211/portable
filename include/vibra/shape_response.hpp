#pragma once

#include <cstddef>
#include <cstdint>

namespace vibra {

// V10 ViEngine.dll 0x180387740: a pure integer-mode dispatcher returning one
// signed 32-bit value. The examined binary has five non-zero profiles:
//   1: round_half_away_from_zero(1000 * exp(double(wrap_neg_i32(input)) / 10))
//   2: round_half_away_from_zero(1000 * exp(-(double(input) / 10)^2))
//   3: 1
//   4: abs_i32(input) == 25 ? 1000 : 0
//   5: abs_i32(input) <= 100 (signed comparison)
//        ? round_half_away_from_zero(1000 * abs(sin(double(input) * pi / 100)))
//        : 0
// Every other mode returns zero. abs_i32 and wrap_neg_i32 have the native
// two's-complement overflow behaviour: abs(INT32_MIN) is still INT32_MIN and
// wrap_neg(INT32_MIN) is still INT32_MIN. The signed comparison for mode 5
// therefore accepts INT32_MIN. The printed signed-integer conversion truncates
// toward zero after adding/subtracting 0.5 according to the sign. A rounded
// result outside signed int32 (including positive infinity from exponential
// growth) produces the native cvttsd2si indefinite value 0x80000000.
//
// This is a reconstruction of an observed arithmetic leaf, not an Aura line
// generator or a claim about where its callers use those values. Modes 1, 2,
// and 5 call the process C runtime's double exp/exp/sin. The portable build calls
// std::sin/std::exp with the native binary64 operand order; frozen native
// vectors bound the verified input/ABI set and are not a proof that every
// conforming libm returns the same rounded integer for every int32 input.
std::int32_t shape_response_value(std::int32_t input,
                                  std::int32_t mode) noexcept;

// V10 ViEngine.dll 0x180387540: fill output[i] for 0 <= i < count with the
// corresponding profile value. centered == false uses input i. centered ==
// true uses abs_i32(i - count / 2), where count / 2 is truncating integer
// division and the distance is unsigned in effect for positive count:
// count 4 gives 2,1,0,1 and count 3 gives 1,0,1. The native routine accepts
// any nonzero low byte of its third argument; this Boolean interface groups
// all of those values under true.
//
// count may be zero; a non-null output succeeds without writing. count above
// INT32_MAX or a null output returns false without touching output. For a
// valid non-empty call every slot is written, including for unknown modes
// (which write zeros). The implementation does not allocate, read state, or
// depend on alignment. The function never reads output as an input.
bool fill_shape_response(std::int32_t* output, std::size_t count,
                         std::int32_t mode, bool centered) noexcept;

}  // namespace vibra
