#pragma once

#include <cstdint>

namespace vibra::portable {

// Value-level reconstruction of the integer routine at V10 ViEngine.dll virtual
// address 0x180354860 (RVA 0x354860), encountered alongside the Aura row path.
// This is a caller-buffer image-to-grid transform, not an Aura row generator,
// a video pipeline, or a claim about the higher-level use of the resulting
// values.
//
// The native input is a row-major uint16 plane of width * height samples.  It
// partitions the height into 48 row bands and the width into 60 column bands:
//     row_begin(r) = floor(r * height / 48), r = 0..48
//     col_begin(c) = floor(c * width / 60),  c = 0..60
// Cell (r,c) covers [row_begin(r),row_begin(r+1)) x
// [col_begin(c),col_begin(c+1)).  If that rectangle is empty, the cell is zero.
// Otherwise let S be the integer sum of its uint16 values and A its area.  The
// output is
//     floor(((S * 255) mod 2^32) / A)   (unsigned division),
// written as a uint32 row-major 48 x 60 grid.  The multiplication wraparound
// is observable; the result is not clamped to 0..255.
//
// Supported calls require non-null input and output, positive width and height,
// width * height <= INT32_MAX, and
//     ceil(width / 60) * ceil(height / 48) <= 65537.
// The last bound guarantees that no cell sum can overflow uint32 (65537 * 65535
// = UINT32_MAX).  The signed-index bound also keeps every native row*width
// address calculation in its positive int32 range.  input must provide
// width*height aligned uint16_t values; output must provide 2880 aligned
// uint32_t values.  The two buffers must not overlap.  On invalid arguments the
// function returns false and leaves output unchanged.  Valid calls write all
// 2880 values and return true.  This helper does not allocate, store global
// state, use SIMD or host floating point, or reinterpret object bytes.
bool scaled_block_mean_u16_48x60(const std::uint16_t* input,
                                 std::int32_t width,
                                 std::int32_t height,
                                 std::uint32_t* output) noexcept;

}  // namespace vibra::portable
