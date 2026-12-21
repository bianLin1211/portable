#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace vibra::portable {

// Geometry of the one native Aura front-end configuration validated here:
// a tightly packed, top-down, native uint16 grayscale source frame (640x480).
inline constexpr int kAuraDefaultWidth = 640;
inline constexpr int kAuraDefaultHeight = 480;
inline constexpr int kAuraGridWidth = 60;
inline constexpr int kAuraGridHeight = 48;

struct AuraPoint {
    std::int32_t x = 0;
    std::int32_t y = 0;
};

// Owned intermediates and outputs of the native default Aura front end.
// This is a data result only; it does not run the later exported statistics.
struct AuraDefaultResult {
    std::int32_t center_column = 0;
    std::int32_t center_position = 0;
    std::array<std::int32_t, kAuraGridWidth * kAuraGridHeight> grid{};
    std::array<AuraPoint, kAuraDefaultHeight> boundary{};
    std::array<std::int32_t, kAuraGridHeight> left_extent{};
    std::array<std::int32_t, kAuraGridHeight> right_extent{};
    std::array<AuraPoint, kAuraDefaultHeight> left_curve{};
    std::array<AuraPoint, kAuraDefaultHeight> right_curve{};
};

// Reconstruct the native default Aura front end for a 640x480 uint16 source:
// boundary, 60x48 downsampling/threshold/ridge filtering, center corridor,
// left/right extents and the two 480-pixel curves. The source is read-only.
//
// Numeric details were recovered from the native Windows x64 engine and
// compared field-by-field against captured native states. This is a
// source-level portable reconstruction, not a generic Aura implementation:
// other sizes, modes and the upstream RGB -> uint16 pipeline are not handled.
// Returns false and clears output when source16 is null.
bool build_aura_default_640x480(const std::uint16_t* source16,
                                AuraDefaultResult& output) noexcept;

}  // namespace vibra::portable
