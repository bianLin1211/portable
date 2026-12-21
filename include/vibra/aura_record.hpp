#pragma once

#include "vibra/aura.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vibra::portable {

// Size of one row in the captured x64 native aura result array.
constexpr std::size_t kAuraNativeRecordBytes = 104;

// Deterministic binary32/integer scalar cells in one observed x64 native row.
// These member names identify byte positions, not inferred domain meanings.
// The four 32-bit words at offsets 32, 36, 40 and 44 are deliberately absent:
// they contain process-specific pointers/state in the captured records and are
// not portable row data. All other cells are decoded without reinterpretation.
struct AuraNativeRowScalars {
    std::array<std::int32_t, 8> int00_to_28{};
    float float48 = 0.0f;
    float float52 = 0.0f;
    std::array<std::int32_t, 4> int56_to_68{};
    std::int32_t color_left = 0;   // offset 72, also exported by GetAura
    std::int32_t color_right = 0;  // offset 76
    float float80 = 0.0f;
    float float84 = 0.0f;
    std::array<std::int32_t, 2> int88_and_92{};
    std::int32_t width_left = 0;   // offset 96, also exported by GetAura
    std::int32_t width_right = 0;  // offset 100
};

// Decode the deterministic scalar cells of one native 104-byte row. This is
// a layout adapter only: it neither generates a row nor assigns semantics to
// the unnamed cells. float48/52/80/84 retain the observed binary32 bit
// patterns, including signed zero, through a 32-bit bit copy. A null record
// or fewer than 104 bytes clears output and returns false. No alignment is
// required and the byte order of the captured x64 record is little-endian.
bool decode_native_aura_row_scalars(const std::uint8_t* record, std::size_t bytes,
                                    AuraNativeRowScalars& output) noexcept;

// Export the four fields returned by native GetAura from one 104-byte row
// record. This is the native-record -> exported-line boundary only. The
// record is a little-endian snapshot from the Windows oracle; its other
// fields are intentionally not exposed as a portable struct because their
// generation algorithm is not yet reconstructed.
//
// Width fields are at byte offsets 96 and 100, colour fields at 72 and 76.
// On success output contains (width_left, width_right, color_left,
// color_right). A short record or a null record clears output and returns
// false. No alignment requirement is imposed on record.
bool decode_native_aura_line(const std::uint8_t* record, std::size_t bytes,
                             AuraLine& output) noexcept;

}  // namespace vibra::portable
