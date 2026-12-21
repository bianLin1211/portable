#pragma once

#include <cstddef>
#include <cstdint>

namespace vibra {

// Reconstructs the normalized two-dimensional float Gaussian weights generated
// by ViEngine.dll 0x180387830.  The native routine initializes an owning
// mmx_array2<float> whose row-major storage has `width` floats per row and
// `height` rows, then normalizes every float in place by the binary32 sum.
//
// The portable function writes into caller-owned storage: `output_capacity`
// is the number of float elements, not bytes.  A successful call sets
// floats_written to width*height.  It does not allocate or retain state.
//
// Supported domain: width>0, height>0, width*height<=INT32_MAX, radius is a
// positive normal binary32 value, and the native denominator and scale remain
// positive normal binary32 values (so the normalization sum is well-defined).
// Invalid requests, a null output, or insufficient capacity return false,
// leave output untouched, and set floats_written=0.  Disjoint storage is
// required.  The arithmetic and libm expf are those of the host platform;
// bit-for-bit results are verified against the supplied native fixtures only.
bool gaussian_kernel_weights_2d(float radius, std::int32_t width,
                                std::int32_t height, float* output,
                                std::size_t output_capacity,
                                std::size_t& floats_written) noexcept;

}  // namespace vibra
