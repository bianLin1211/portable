#pragma once

#include <cstdint>

namespace vibra {

// Portable bounded weighted sample reconstructed from ViEngine.dll
// 0x180387ab0.  The native routine reads normalized Gaussian weights through
// a native matrix object; this interface takes its caller-owned row-major
// weight storage directly and does not construct that object or allocate.
//
// For source[width * height] and weights[kernel_width * kernel_height]:
//   * x in [0,width), y in [0,height);
//   * the patch is positioned around (x,y), with a nonnegative left/top edge,
//     then slid inward if it would extend past the right/bottom boundary;
//   * weights and source patch elements are multiplied and accumulated in
//     row-major order, with a separate binary32 rounding at every multiply
//     and every add (the native mulss/addss sequence);
//   * if original_minus_sum is false, value is the accumulated sum; otherwise
//     value is original_pixel(source[y*width+x]) minus that sum.
//
// original_pixel may be null or point to writable storage.  On success, a
// nonnull original_pixel receives the source pixel bit pattern, irrespective
// of original_minus_sum.  value is always written on success.  Outputs must
// not alias the input buffers or each other.
//
// The numeric capture domain is finite binary32 source/weight values whose
// separate binary32 products, running sums and optional final difference
// remain finite.  Non-finite inputs or intermediates are rejected.  Ordinary
// positive-normal and subnormal finite storage is accepted; no normalization
// or positivity of weights is imposed.  On any failure, value is positive
// zero, original_pixel is left untouched, and false is returned.
//
// Additional checked domain: width, height, kernel_width and kernel_height
// are positive; kernel_width <= width; kernel_height <= height;
// width*height <= INT32_MAX; width+kernel_width and height+kernel_height are
// each <= INT32_MAX.  These limits keep the native-sized index and boundary
// arithmetic well-defined.  This is one scalar sample, not a convolution of
// an entire image.
bool gaussian_weighted_sample(const float *source, std::int32_t width,
                              std::int32_t height, std::int32_t x, std::int32_t y,
                              const float *weights, std::int32_t kernel_width,
                              std::int32_t kernel_height,
                              bool original_minus_sum, float *original_pixel,
                              float &value) noexcept;

}  // namespace vibra
