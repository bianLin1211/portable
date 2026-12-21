#pragma once

#include <cstdint>

namespace vibra::portable {

// Working set of the native ViEngine frame scheduler's elapsed clock.  These
// fields are timing infrastructure, not a replacement for a frame timestamp
// supplied by a video source.
struct EngineFrameClock {
    double counter_frequency = 1.0;
    double baseline_counter_seconds = 0.0;
    double measured_counter_seconds = 0.0;
    double offset_seconds = 0.0;
    double previous_timestamp = 0.0;
    double elapsed_seconds = 0.0;
};

// Matches the freshly constructed engine: only the counter scale and the
// baseline are initialized; all measured/accumulated fields are zero.
void initialize_engine_frame_clock(EngineFrameClock& clock,
                                   double counter_frequency,
                                   double baseline_counter_seconds) noexcept;

// Advances the clock for one accepted image with nonzero width and height.
// counter_ticks is a signed performance-counter reading (for example a QPC
// value on Windows) and frame_timestamp is the caller's timestamp (seconds).
// The counter source and scale are supplied by the host; this routine uses no
// Windows API and performs only double-precision arithmetic in the native
// order: ticks/frequency - baseline, then offset + timestamp.
//
// Native rules:
//   * a smaller timestamp than the previous one resets the offset to the
//     freshly measured counter seconds;
//   * an offset equal to zero also initializes the offset;
//   * an ordered nonzero offset, and a NaN offset, are retained otherwise;
//   * elapsed_seconds is always offset + frame_timestamp on this path.
// A caller that rejects an image before the scheduler's timing path must not
// call this function, because the native fields do not change in that case.
// Returns the updated elapsed_seconds.  The arithmetic contract assumes the
// default IEEE-754 binary64 rounding mode, as does the other scalar kernels.
double advance_engine_frame_clock(EngineFrameClock& clock,
                                  std::int64_t counter_ticks,
                                  double frame_timestamp) noexcept;

}  // namespace vibra::portable
