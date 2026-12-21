#pragma once

#include <cstdint>

namespace vibra::portable {

// Value-level reconstruction of the integer routine at ViEngine.dll RVA
// 0x3869A0 (preferred VA 0x1803869A0). This is an in-place row-major matrix
// transform, not a claim about which higher-level engine path calls it.
//
// On a valid call values points to width*height writable int32_t elements.
// One call behaves as if it made a private snapshot first and then, for every
// interior cell (row 1..height-2, column 1..width-2), wrote zero to the
// original cell iff its snapshot value is nonzero and at least one of its four
// orthogonal snapshot neighbors is zero. Border cells are never written.
// Only zero versus nonzero matters; other nonzero values are preserved.
// A zero written during this call cannot trigger another clear until the next
// call. Consequently the operation is not idempotent. It is valid to call it
// again on the modified array when further one-layer erosion is desired.
//
// Return contract:
//   * A negative dimension, or width*height > INT32_MAX, returns false and
//     does not inspect or modify values.
//   * A positive element count with values == nullptr returns false and makes
//     no modification.
//   * Zero-sized shapes (zero elements) are accepted even with a null values
//     pointer, return true, and make no modification.
//   * If width < 3 or height < 3, there is no interior cell. The call returns
//     true without allocating a snapshot or modifying values (a positive
//     element count still requires a non-null pointer).
//   * Otherwise the function allocates a private snapshot of width*height
//     int32_t elements, copies values into it, and performs the pass. Failed
//     snapshot allocation returns false without modifying values. Success
//     returns true.
//
// The prototype uses O(width*height) temporary storage and a host allocation;
// it does not promise the native routine's allocator, alignment, timing, or
// exception behavior. Buffers that are too small for width*height elements,
// dangling pointers, and threads concurrently modifying the same values are
// outside the contract. This interface does not depend on Win32 or the DLL.
bool erase_nonzero_with_zero_neighbor_i32(std::int32_t* values,
                                          std::int32_t width,
                                          std::int32_t height) noexcept;

}  // namespace vibra::portable
