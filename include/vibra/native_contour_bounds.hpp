#pragma once

#include <cstddef>
#include <cstdint>

namespace vibra::portable {

// Recovered source-bound generators from the isolated native routine at
// ViEngine.dll RVA 0x354250. Outputs contain two int32 values per row:
// [first boundary value, row index]. These branches do not produce XML.
bool generate_native_contour_mode0_rect(
    std::int32_t width, std::int32_t height, std::int32_t* left_pairs,
    std::int32_t* right_pairs, std::int32_t& center) noexcept;

bool generate_native_contour_mode5_arcs(
    std::int32_t width, std::int32_t height, std::int32_t* left_pairs,
    std::int32_t* right_pairs, std::int32_t& center) noexcept;

// Recovered raw scratch generator from RVA 0x357150. Each output row contains
// two int32 values: [left extent, right extent]. A height change normally
// causes native allocation; this leaf only computes the rows in caller memory.
// For width or height below 64 the native branch is rectangular; otherwise it
// uses the nonlinear profile and mirrors rows after the join point.
bool generate_native_vertical_pairs(
    std::int32_t width, std::int32_t height, std::int32_t* pairs) noexcept;

// The complete mode-0 bounds path of RVA 0x354250 for both dimensions <=64,
// including the nonlinear 64x64 case rejected by mode0_rect. P/Q pairs carry
// [bound, row index], matching generator output rather than post-clamp limits.
bool generate_native_contour_mode0_small(
    std::int32_t width, std::int32_t height, std::int32_t* left_pairs,
    std::int32_t* right_pairs, std::int32_t& center) noexcept;

// Recovered mode-3 bounds from RVA 0x356790, reached through 0x354250 with
// filterCONTOUR=3 and slot zero. The caller supplies a row-major signed
// 16-bit mask of width*height samples. Nonzero samples locate extents at an
// offset of three columns; missing/out-of-half bounds collapse to center.
// Outputs remain [bound, row index] pairs and do not imply valid image edges.
bool generate_native_contour_mode3_mask(
    std::int32_t width, std::int32_t height, const std::int16_t* mask,
    std::int32_t* left_pairs, std::int32_t* right_pairs,
    std::int32_t& center) noexcept;

// The eleven-slot detector snapshot read by the native tracked-rectangle
// generator. Fields are x0, y0, x1, y1; inactive rectangles are not read.
struct NativeContourTrackedRect {
    std::int32_t x0;
    std::int32_t y0;
    std::int32_t x1;
    std::int32_t y1;
};

constexpr std::size_t kNativeContourTrackerSlotCount = 11;

// Recovered RVA 0x356bd0, called for filterCONTOUR=2 (mode 2) and 4 (mode 4).
// active_slots and rectangles each describe 11 slots; a nonzero active byte
// selects a tracked rectangle. With no active slot, or mode 2 at a nonzero
// slot, every row is centered at width/2. Otherwise mode 2 scans active slots
// from zero with best area initially -1, replacing the choice when
// best < candidate or best < 0; nonnegative areas thus keep the first maximum
// while a negative best is replaced by every later active slot. Mode 4 reads
// only its own slot (zero if inactive). The selected rectangle yields an
// ellipse-like row extent followed by the native asymmetric clamps. This is an
// isolated bounds leaf, not the detector that creates the rectangles, and does
// not produce or validate XML.
bool generate_native_contour_tracked_rect(
    std::int32_t width, std::int32_t height, std::int32_t mode,
    std::int32_t slot, const std::uint8_t* active_slots,
    const NativeContourTrackedRect* rectangles, std::int32_t* left_pairs,
    std::int32_t* right_pairs, std::int32_t& center) noexcept;

}  // namespace vibra::portable
