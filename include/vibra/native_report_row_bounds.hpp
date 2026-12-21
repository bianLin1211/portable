#pragma once

#include <cstddef>
#include <cstdint>

namespace vibra::portable {

// Native ViEngine.dll RVA 0x354590 prepares per-row left/right limits from two
// signed integer bound arrays before the high/low report producer runs. This
// portable leaf covers that clamping/counting step only: it does not construct
// the upstream row-bound arrays, select channel/mode/slot, or publish XML.
struct NativeReportRowLimits {
    // Last valid row; zero when no row is valid.
    std::int32_t last_valid_row = 0;
    // First valid row with a nonzero index; zero when none exists.
    std::int32_t first_nonzero_valid_row = 0;
};

// The native helper reads one signed 32-bit bound per eight-byte source slot
// from each input array. This API takes the extracted bounds directly.
//
// Supported domain: width in [0, INT32_MAX / 2], rows <= INT32_MAX, rows and
// width fit the native int32 loop. All arithmetic on bounds mirrors signed
// 32-bit wrapping in the helper. Output pointers must be non-null; input
// pointers may be null only when rows is zero. On false, no output is changed.
bool native_report_row_bounds(const std::int32_t* source_left,
                              const std::int32_t* source_right,
                              std::size_t rows,
                              std::int32_t width,
                              std::int32_t center,
                              std::int32_t* output_left,
                              std::int32_t* output_right,
                              std::int32_t& output_center,
                              NativeReportRowLimits& limits) noexcept;

}  // namespace vibra::portable
