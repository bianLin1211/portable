#pragma once

#include "vibra/histh_measurement.hpp"

#include <array>
#include <cstdint>

namespace vibra::portable {

// Offline measurement adapter over the already recovered, independently
// implemented native report row producer (ViEngine RVA 0x392690).
//
// It consumes the actual binary32 luminance image produced by the portable
// core. For each interior row y=2..height-3 it runs the recovered producer
// with the controlled full-row bounds [0,width), split at width/2. N uses the
// producer's n_raw array and F its separate f_aux array. The producer clears
// bin zero of both arrays before publishing them.
//
// ALIGNED/UNALIGNED remain explicit portable strata by even/odd absolute row.
// They are not a claim about vendor alignment semantics. Aggregation over
// selected frames is exact uint64 bin addition followed by one binary32 cast.
// This does not reproduce the unrecovered vendor report-window accumulator,
// channel selection, stored-record ownership, or persistence policy, so the
// resulting artifact must continue to say native_report_equivalent=false.
class RecoveredReportHisthMeasurement {
public:
    static constexpr std::size_t bin_count = HisthMeasurement::bin_count;

    void reset() noexcept;
    void set_max_fps(double max_fps);
    double max_fps() const noexcept { return max_fps_; }

    // Offer one already converted luminance frame in the same source-time
    // domain as DefaultStreamAnalyzer. A selected frame is measured from its
    // own samples. A rate-limited frame contributes nothing. Invalid input or
    // a rejected producer call makes this accumulator unavailable until reset;
    // it never publishes a partially accumulated histogram.
    bool offer_frame(const float* luminance, std::uint32_t width,
                     std::uint32_t height, double source_time_seconds) noexcept;

    std::uint64_t accepted_frames() const noexcept { return frames_; }
    bool snapshot(std::uint32_t width, std::uint32_t height,
                  HisthMeasurementSnapshot& result) const noexcept;

private:
    std::array<std::array<std::array<std::uint64_t, bin_count>, 2>, 2> counts_{};
    std::array<std::uint64_t, 2> n_samples_{};
    std::array<std::uint64_t, 2> f_samples_{};
    std::uint64_t frames_ = 0;
    std::uint64_t source_frames_seen_ = 0;
    std::uint64_t skipped_frames_ = 0;
    std::uint64_t lanes_per_frame_ = 0;
    double first_time_ = 0.0;
    double last_time_ = 0.0;
    double max_fps_ = 0.0;
    std::uint32_t width_ = 0;
    std::uint32_t height_ = 0;
    bool have_geometry_ = false;
    bool invalid_ = false;
};

}  // namespace vibra::portable
