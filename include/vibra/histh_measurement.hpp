#pragma once

#include "vibra/f1x.hpp"

#include <array>
#include <cstdint>

namespace vibra::portable {

// Own measurement upstream for the native-shaped _histH.xml artifact.
//
// This is deliberately NOT a reconstruction of the vendor report accumulator.
// It measures two quantities independently on every evaluated default-F1X
// lane in every accepted frame:
//   N_B0 ("input amplitude"): the actual binary32 luminance sample entering
//          F1X, rounded-to-nearest-even and clamped to 0..255;
//   F_B0 ("weighted response"): the F1X contrast-weighted adjacent-frame
//          response actually produced by the kernel, transformed with the
//          recovered positive F histogram rule trunc(value+0.5), dropping
//          rounded zero and clamping to 255.
// The two series use separate arrays. FFT, frequency histograms, ProcDT and
// the retired F6/F9 candidates never feed this accumulator.
//
// ALIGNED and UNALIGNED are independent measurement strata of this portable
// core: ALIGNED is an even absolute interior row y, UNALIGNED an odd one.
// This is an explicit estimator definition, not a claim about the vendor's
// alignment semantics. Each stratum has its own N and F count arrays.
class HisthMeasurement {
public:
    static constexpr std::size_t bin_count = 256;
    enum class Stratum : std::uint8_t { aligned = 0, unaligned = 1 };

    void reset() noexcept;
    // Optional measurement-rate ceiling. Zero (the default) observes every
    // frame; a positive finite value commits a frame only when its source time
    // is at least 1/value seconds after the previously committed frame.
    // Changing the ceiling clears this histogram accumulator (including its
    // source-time anchor); it never changes the analyzer's other metrics.
    // Throws std::invalid_argument for negative or non-finite values.
    void set_max_fps(double max_fps);
    double max_fps() const noexcept { return max_fps_; }
    // Allocation-free hot path called by f1x_statistics_observed. One lane is
    // assigned to exactly one stratum; N always gets one sample, F only when
    // its rounded bin is nonzero.
    void observe_lane(const F1xLaneObservation& lane) noexcept;
    // Called once after a frame has been accepted by DefaultStreamAnalyzer.
    void accept_frame(double source_time_seconds,
                      std::uint32_t evaluated_lanes) noexcept;

    std::uint64_t accepted_frames() const noexcept { return frames_; }
    bool snapshot(std::uint32_t width, std::uint32_t height,
                  struct HisthMeasurementSnapshot& result) const noexcept;

private:
    void clear_pending() noexcept;
    std::array<std::array<std::array<std::uint64_t, bin_count>, 2>, 2> counts_{};
    std::array<std::array<std::array<std::uint64_t, bin_count>, 2>, 2> pending_counts_{};
    std::array<std::uint64_t, 2> n_samples_{};
    std::array<std::uint64_t, 2> f_samples_{};
    std::array<std::uint64_t, 2> pending_n_samples_{};
    std::array<std::uint64_t, 2> pending_f_samples_{};
    std::uint64_t frames_ = 0;
    std::uint64_t source_frames_seen_ = 0;
    std::uint64_t skipped_frames_ = 0;
    std::uint64_t evaluated_lanes_ = 0;
    std::uint32_t lanes_per_frame_ = 0;
    double first_time_ = 0.0;
    double last_time_ = 0.0;
    double max_fps_ = 0.0;
};

struct HisthSeriesSnapshot {
    std::array<float, HisthMeasurement::bin_count> n_counts{};
    std::array<float, HisthMeasurement::bin_count> f_counts{};
    std::uint64_t n_samples = 0;
    std::uint64_t f_samples = 0;
    std::int32_t n_peak_bin = 0;
    std::int32_t f_peak_bin = 0;
};

struct HisthCategorySnapshot {
    HisthSeriesSnapshot n_b0;
    HisthSeriesSnapshot f_b0;
};

struct HisthMeasurementSnapshot {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint64_t accepted_frames = 0;
    // Frames offered to accept_frame(), including rate-limited frames. When
    // max_fps is zero these equal accepted_frames and skipped is zero.
    std::uint64_t source_frames_seen = 0;
    std::uint64_t skipped_by_rate_limit = 0;
    std::uint64_t evaluated_lanes_per_frame = 0;
    double first_source_time = 0.0;
    double last_source_time = 0.0;
    double duration_seconds = 0.0;
    float measurement_fps = 0.0f;
    float c_fps = 0.0f;
    // Zero means unlimited. Positive values describe the portable minimum
    // inter-frame-time sampler, not the vendor report accumulator.
    double configured_max_fps = 0.0;
    double sampling_interval_seconds = 0.0;
    HisthCategorySnapshot aligned;
    HisthCategorySnapshot unaligned;
};

}  // namespace vibra::portable
