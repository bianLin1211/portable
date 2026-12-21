#include "vibra/timed_default_stream.hpp"

#include <cmath>
#include <stdexcept>

namespace vibra::portable {
namespace {

EngineFrameClock make_initial_clock(double counter_frequency,
                                    double baseline_counter_seconds) {
    if (!std::isfinite(counter_frequency) || !(counter_frequency > 0.0) ||
        !std::isfinite(baseline_counter_seconds)) {
        throw std::invalid_argument(
            "timed default stream requires a finite positive counter frequency "
            "and a finite baseline");
    }
    EngineFrameClock clock{};
    initialize_engine_frame_clock(clock, counter_frequency,
                                  baseline_counter_seconds);
    return clock;
}

} // namespace

TimedDefaultStreamAnalyzer::TimedDefaultStreamAnalyzer(
    std::uint32_t width, std::uint32_t height, double counter_frequency,
    double baseline_counter_seconds, PeriodBiquadTaps period_taps)
    : clock_(make_initial_clock(counter_frequency, baseline_counter_seconds)),
      stream_(width, height, period_taps) {}

bool TimedDefaultStreamAnalyzer::start_engine(
    std::int64_t startup_counter_ticks, double startup_timestamp) noexcept {
    if (stream_.frame_count() != 0u || !std::isfinite(startup_timestamp)) {
        return false;
    }
    EngineFrameClock fresh{};
    initialize_engine_frame_clock(fresh, clock_.counter_frequency,
                                  clock_.baseline_counter_seconds);
    advance_engine_frame_clock(fresh, startup_counter_ticks, startup_timestamp);
    if (!std::isfinite(fresh.measured_counter_seconds) ||
        !std::isfinite(fresh.offset_seconds) ||
        !std::isfinite(fresh.elapsed_seconds)) {
        return false;
    }
    clock_ = fresh;
    return true;
}

std::optional<DefaultStreamFrame> TimedDefaultStreamAnalyzer::push(
    const Bgr24Frame& frame, std::int64_t counter_ticks,
    double frame_timestamp) {
    if (!std::isfinite(frame_timestamp)) {
        return std::nullopt;
    }

    // Neither stage receives observable state until both have accepted this
    // call. In particular, stream_.push may allocate before mutating its state.
    EngineFrameClock candidate = clock_;
    const double elapsed = advance_engine_frame_clock(
        candidate, counter_ticks, frame_timestamp);
    auto published = stream_.push(frame, elapsed);
    if (!published) {
        return std::nullopt;
    }
    clock_ = candidate;
    return published;
}

} // namespace vibra::portable
