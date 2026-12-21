#pragma once

#include <cstddef>
#include <cstdint>

namespace vibra::portable {

// Outputs of the default F1X statistics worker. Floating sums use the native
// worker's eight independent horizontal AVX-lane accumulators and reduction
// tree; the compiler-dependent reduction order is not exposed as an API.
//
// "Respond" is the thresholded, local-contrast-weighted frame difference.
// "Alive" counts the lanes whose processed response is nonzero.
struct F1xStatistics {
    float sum_current = 0.0f;
    float sum_respond = 0.0f;
    float sum_alive = 0.0f;
    float sum_central = 0.0f;
    float sum_peripheral = 0.0f;
    std::uint32_t central_vectors = 0;
    std::uint32_t peripheral_vectors = 0;
    std::uint32_t respond_lanes = 0;
    std::uint32_t evaluated_lanes = 0;
};

// Optional native uint32 output maps for the default worker. `lut` points to
// the 256-entry table; `respond_output` and `alive_output`, when non-null,
// each point to width*height writable values. Respond lanes map to
// lut[round_nearest_even(clamp(processed, 255))]; evaluated lanes map to
// lut[255] when alive or lut[0] when dead. Border rows are untouched.
struct F1xMappedOutputs {
    const std::uint32_t* lut = nullptr;
    std::uint32_t* respond_output = nullptr;
    std::uint32_t* alive_output = nullptr;
};

// One evaluated F1X lane as actually seen by the kernel, after luminance
// conversion and contrast weighting (or after the threshold when dead).
// Observers run synchronously on the caller's thread. They must not throw and
// must not modify `previous`; their work is not allowed to affect kernel output.
struct F1xLaneObservation {
    float current_luma = 0.0f;
    float processed_respond = 0.0f;
    std::size_t x = 0;
    std::size_t y = 0;
};
using F1xLaneObserver = void (*)(void* context,
                                 const F1xLaneObservation& lane) noexcept;

// Portable reconstruction of the default F1X temporal statistics kernel.
// `current` is a tightly packed row-major float32 luminance image and
// `previous` is caller-owned float32 state of the same size, zeroed before the
// first call and updated in place. Width must be a positive multiple of eight
// and height at least five.
//
// The fixed algorithm computes the absolute adjacent-frame difference, keeps
// differences >= 8.0f, multiplies by
// (255 - min(4 * max(|current-min3x3|, |max3x3-current|), 255)) / 255, then
// counts nonzero lanes and accumulates central/peripheral values. Rows
// 2..height-3 are evaluated. An eight-lane chunk belongs to central when its
// starting column satisfies width/4 <= x < 3*width/4.
//
// Invalid arguments, including a requested map without a LUT, clear output and
// leave previous and output maps untouched. No allocation, I/O, or OS dependency.
bool f1x_statistics(const float* current, float* previous,
                    std::size_t width, std::size_t height,
                    F1xStatistics& output,
                    const F1xMappedOutputs* mapped = nullptr) noexcept;

// Same kernel and argument validation as f1x_statistics, plus a read-only
// synchronous observation hook for each evaluated lane. A null observer is
// exactly f1x_statistics. This is an upstream measurement tap, not a new
// native statistic: it exposes the scalar luma value and processed response
// used at that lane, without changing their arithmetic or return values.
bool f1x_statistics_observed(const float* current, float* previous,
                             std::size_t width, std::size_t height,
                             F1xStatistics& output,
                             const F1xMappedOutputs* mapped,
                             F1xLaneObserver observer, void* context) noexcept;

// The default F1X release ratio: sum_alive / evaluated_lanes, or zero when no
// lanes were evaluated. This is a proportion in [0, 1], not a percentage.
float f1x_ratio(const F1xStatistics& statistics) noexcept;

}  // namespace vibra::portable
