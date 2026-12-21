#ifndef VIBRA_THRESHOLD_MASK_HPP
#define VIBRA_THRESHOLD_MASK_HPP

#include <cstddef>
#include <cstdint>

namespace vibra {
namespace portable {

// Value-level migration of the in-place binary32 mask leaf at virtual address
// 0x180386220 (RVA 0x386220) in the observed x64 ViEngine.dll.
//
// For each logical word the comparison is strictly ordered greater-than:
// true produces positive 255.0f (0x437f0000), false produces +0.0f. Inputs
// that are NaN, a NaN threshold, equality, and signed-zero equality compare
// false. The comparison uses raw binary32 ordering and does not promise FP
// exception flags. Only value transformation is covered, not caller semantics.
//
// The native loop advances 16 bytes but loads and stores an entire 32-byte
// vector. Its overlapping windows consequently apply the mask twice to every
// logical word after the first four, and the final iteration also touches four
// words past the logical payload. The portable function reproduces the twice-
// masked values within count, but deliberately does not read or write beyond
// count. It applies the mask once to indices 0..3 and twice to indices >= 4.
//
// On success returns true and writes exactly count floats in values. count
// must be a multiple of four in [0, INT32_MAX]; count zero succeeds even for a
// null pointer and writes nothing. A positive count requires non-null values.
// Unsupported counts or a null non-empty buffer return false without touching
// values. threshold may have any binary32 bit pattern. values must be a valid,
// writable, non-overlapping array of count floats; alignment beyond float is
// not required. The function is stateless, allocates nothing, and performs no
// floating-point arithmetic on the elements.
bool threshold_f32_gt_mask255_in_place(float* values, std::size_t count,
                                       float threshold) noexcept;

}  // namespace portable
}  // namespace vibra

#endif
