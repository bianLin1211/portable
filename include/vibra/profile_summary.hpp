#pragma once

#include <cstddef>
#include <cstdint>

namespace vibra::portable {

// Four scalar outputs of the native V10 ViEngine.dll routine at 0x180387030.
// This is an arithmetic leaf, not a claim about which signal, track, or image
// statistic its caller uses it for.
struct ShiftedProfileSummary {
    float sum = 0.0f;
    float maximum = 0.0f;
    std::int32_t maximum_index = 0;
    std::int32_t nonzero_count = 0;
};

// Reproduces 0x180387030 for a caller-owned uint32 histogram[256]:
//   * Start with maximum = values[0] (unshifted) and maximum_index = base.
//   * For each value, form shifted = binary32(value + 0.5f), then truncate
//     shifted toward zero with the native cvttss2si range/NaN convention.
//   * A zero truncation is ignored completely. Otherwise add shifted to the
//     binary32 running sum (initial +0), update the maximum/index when
//     shifted >= maximum (the later index wins ties), and count it.
//   * Increment histogram[0..255]: negative/out-of-range truncations enter
//     bin zero, positive values above 255 enter bin 255, and existing counts
//     are retained and incremented modulo 2^32.
// Values are read left to right. maximum_index is the two's-complement wrap
// of base + zero-based sample offset; no memory is addressed with that index.
//
// The portable API supports finite binary32 values for which each shifted
// value and every intermediate running sum remain finite. On that domain it
// follows the observed native result bits. For inputs outside that domain
// (including non-finite values or an overflowing sum), null pointers, or
// count > INT32_MAX it returns false. Failure is atomic: histogram is not
// changed and summary is reset to zero. Success retains the caller's initial
// histogram counts and replaces summary with the result.
//
// count may be zero. As in the native routine, values[0] is still read to seed
// maximum; therefore values must address at least max(count, 1) floats and
// histogram must address 256 uint32 words. The histogram must not overlap the
// input values. No allocation, global state, SIMD intrinsic, or additional
// SIMD alignment requirement is present in the portable implementation.
bool summarize_shifted_profile(const float* values,
                               std::size_t count,
                               std::int32_t base_index,
                               std::uint32_t* histogram,
                               ShiftedProfileSummary& summary) noexcept;

}  // namespace vibra::portable
