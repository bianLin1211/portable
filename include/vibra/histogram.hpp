#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace vibra::portable {

// Integer histogram and normalized-float histogram layouts used by the
// statistics view. These are fixed-width, endian-independent value types.
using Histogram256 = std::array<std::int32_t, 256>;
using NormalizedHistogram256 = std::array<float, 256>;

// Normalizes a 256-bin integer histogram by its largest bin.
// A zero/negative-only histogram maps to all zeros.
// This function is pure, allocation-free and has no OS or SIMD dependency.
// When the input is a native SDK permille view, this is a lower-bound estimate
// (integer truncation has already discarded sub-permille information), not a
// bit-exact inverse. See quantize_histogram_permille for the exact native
// float32 -> scaled int32 direction.
NormalizedHistogram256 normalize_histogram(const Histogram256& bins) noexcept;

// Reproduces the native scaled histogram view for a normalized float32
// histogram: each bin is multiplied by 1000.0f in binary32 and truncated
// toward zero to int32. Inputs must all be finite and in [0, 1]. On failure
// (any bin outside that domain or NaN/Inf), scaled is filled with zeros and
// false is returned. Pure, allocation-free and OS/SIMD independent.
bool quantize_histogram_permille(const NormalizedHistogram256& normalized,
                                 Histogram256& scaled) noexcept;

// Native ViEngine 0x180386130 observed value-level leaf.  Starting from an
// all-zero uint32 histogram, round each finite binary32 value to the nearest
// integer with ties to even, then increment only converted words that compare
// unsigned-less-than bin_count.  Negative rounded values, NaN, infinities and
// out-of-int32-range conversions are therefore ignored.  Values in (-0.5, 0]
// and values that round to zero contribute to bin zero.
//
// rows * cols is a signed 32-bit product in the native routine; this portable
// interface takes the already validated nonnegative element count.  The
// native loop processes eight values per iteration with no scalar tail.  This
// function accepts count in [0, INT32_MAX] that is a multiple of eight.  A
// zero count accepts a null values pointer and only clears the histogram.
// bin_count must be in [1, 32767] (the observed positive int16 range), and
// histogram must point to bin_count writable uint32 words.  The value and
// histogram storage must not overlap.
//
// The explicit binary32 bit decoder gives fixed nearest-even rounding without
// reading MXCSR, independent of the caller's floating-point environment.  It
// is pure, allocation-free and does not require AVX.  On invalid arguments it
// returns false without changing the histogram.  On success every bin is
// replaced by its final count and true is returned.
bool histogram_rounded_f32(const float* values,
                           std::size_t count,
                           std::uint32_t* histogram,
                           std::int32_t bin_count) noexcept;

}  // namespace vibra::portable
