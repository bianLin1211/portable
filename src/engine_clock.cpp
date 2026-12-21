#include "vibra/engine_clock.hpp"

namespace vibra::portable {
namespace {

double round_after(volatile double value) noexcept { return value; }

}  // namespace

void initialize_engine_frame_clock(EngineFrameClock& clock,
                                   double counter_frequency,
                                   double baseline_counter_seconds) noexcept {
    clock.counter_frequency = counter_frequency;
    clock.baseline_counter_seconds = baseline_counter_seconds;
    clock.measured_counter_seconds = 0.0;
    clock.offset_seconds = 0.0;
    clock.previous_timestamp = 0.0;
    clock.elapsed_seconds = 0.0;
}

double advance_engine_frame_clock(EngineFrameClock& clock,
                                  std::int64_t counter_ticks,
                                  double frame_timestamp) noexcept {
    volatile double ticks = static_cast<double>(counter_ticks);
    volatile double seconds = round_after(ticks / clock.counter_frequency);
    seconds = round_after(seconds - clock.baseline_counter_seconds);
    const double measured = seconds;

    double offset = clock.offset_seconds;
    if (clock.previous_timestamp > frame_timestamp || offset == 0.0) {
        offset = measured;
        clock.offset_seconds = measured;
    }
    volatile double elapsed = round_after(offset + frame_timestamp);
    clock.elapsed_seconds = elapsed;
    clock.previous_timestamp = frame_timestamp;
    clock.measured_counter_seconds = measured;
    return elapsed;
}

}  // namespace vibra::portable
