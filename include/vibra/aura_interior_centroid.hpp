#pragma once

#include <cstddef>
#include <cstdint>

namespace vibra::portable {

// Value-level reconstruction of the interior-grid summary leaf at V10
// ViEngine.dll virtual address 0x180355390 (RVA 0x355390).  This is an
// observed grid-to-scalar helper, not an Aura row generator or a claim about
// how a higher-level estimator consumes its two outputs.
//
// The input is a row-major uint32 grid with at least 57 words per row.  Only
// rows 0..47 and columns 3..56 participate; the native SSE and scalar-tail
// paths agree on this half-open interior.  A cell contributes iff it is
// nonzero; its magnitude and signed interpretation do not matter.  Columns
// 0..2, columns >= 57, and rows >= 48 are not read for their values.
// Let C be the number of participating nonzero cells and S the ordinary
// integer sum of their column indices (not row indices).
//
// If C is zero:
//     *rounded_column = 0
//     *scaled_out     = 0   (when scaled_out is non-null)
// Otherwise:
//     *rounded_column = (S + floor(C / 2)) / C
//     *scaled_out     = floor(width * S / (60 * C)) + floor(width / 120)
// where both divisions in scaled_out are separate nonnegative integer
// truncations.  The result is not clamped.  The count-zero case still writes
// zero through a non-null scaled_out, exactly as the native branch does; a
// null scaled_out writes nothing.
//
// Supported calls require non-null rounded_column and grid,
// 57 <= row_stride_words <= INT32_MAX, and enough address space for
// 48 * row_stride_words uint32 words.  source_width must be in 0..INT32_MAX.
// When scaled_out is non-null and C > 0, width * S must not exceed INT32_MAX;
// this keeps the native signed 32-bit multiply and division in the range
// reconstructed by the formula.  rounded_column and, when supplied,
// scaled_out must be distinct and must not overlap the grid storage.  On an
// unsupported call the function returns false and leaves both outputs
// unchanged.  Success writes rounded_column, writes *scaled_out when
// non-null, returns true, and leaves the grid unchanged.
//
// The function allocates nothing and uses no global state, SIMD, or floating
// point.  No claim is made for negative source_width or native integer
// overflow outside this supported domain.
bool aura_interior_column_centroid_u32(
    const std::uint32_t* grid,
    std::size_t row_stride_words,
    std::int32_t source_width,
    std::int32_t* rounded_column,
    std::int32_t* scaled_out) noexcept;

}  // namespace vibra::portable
