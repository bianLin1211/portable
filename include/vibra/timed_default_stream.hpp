#pragma once

#include "vibra/default_stream.hpp"
#include "vibra/engine_clock.hpp"

#include <cstdint>
#include <optional>

namespace vibra::portable {

// Convenience composition of the native elapsed-clock state machine and the
// default BGR/F1X/FFT/ProcDT stream analyzer. The host still supplies the
// performance-counter reading and video-frame timestamp; this class does not
// acquire a clock, open a device, schedule frames, or reread a frame.
//
// Accepted pushes advance the owned clock exactly as advance_engine_frame_clock
// prescribes, then pass its elapsed seconds to DefaultStreamAnalyzer::push.
// They commit only when both stages accept the frame. Rejected calls, including
// a rewind that produces an elapsed timestamp not newer than the stream's
// previous accepted value, leave both the clock and stream unchanged. An
// allocation failure in the stream likewise leaves the clock unchanged.
//
// This is an explicit synchronous policy, not a claim about asynchronous
// native callback ordering or every native configuration. reset() clears the
// stream history but retains the engine clock, as in the observed native reset.
class TimedDefaultStreamAnalyzer final {
public:
    // Copying owns an independent clock and stream snapshot. Moving transfers
    // both without allocating; the moved-from object is valid only for
    // destruction or whole-object assignment.
    TimedDefaultStreamAnalyzer(const TimedDefaultStreamAnalyzer&) = default;
    TimedDefaultStreamAnalyzer(TimedDefaultStreamAnalyzer&&) noexcept = default;
    TimedDefaultStreamAnalyzer& operator=(const TimedDefaultStreamAnalyzer&) = default;
    TimedDefaultStreamAnalyzer& operator=(TimedDefaultStreamAnalyzer&&) noexcept = default;
    ~TimedDefaultStreamAnalyzer() = default;

    // Throws std::invalid_argument if counter_frequency is not finite and
    // positive, if baseline_counter_seconds is not finite, or if the image
    // geometry is invalid for DefaultStreamAnalyzer. Allocation may throw.
    TimedDefaultStreamAnalyzer(std::uint32_t width, std::uint32_t height,
                               double counter_frequency,
                               double baseline_counter_seconds,
                                   PeriodBiquadTaps period_taps =
                                       DefaultStreamAnalyzer::observed_period_taps());

    // Native engine startup advances the fresh clock once (at timestamp zero
    // in the captured run), before the first video frame is submitted. Seed
    // the clock with the host's counter reading at that startup boundary.
    // Returns false without mutation for a non-finite timestamp, a clock
    // arithmetic result that is not finite, or if any stream frame has
    // already been accepted. Calling this again while
    // frame_count() is zero re-seeds from a fresh clock; this includes after
    // reset(). reset() alone retains the old clock and never re-seeds it.
    bool start_engine(std::int64_t startup_counter_ticks,
                      double startup_timestamp = 0.0) noexcept;

    // Returns nullopt without changing the clock or stream if frame_timestamp
    // is not finite, the derived elapsed timestamp cannot be accepted by the
    // stream, the frame geometry differs, or the frame cannot be processed.
    // A non-divisible clock configuration may produce a non-finite elapsed
    // timestamp for some ticks; such a call is rejected and not committed.
    std::optional<DefaultStreamFrame> push(const Bgr24Frame& frame,
                                           std::int64_t counter_ticks,
                                           double frame_timestamp);

    // Clear only the stream history. Counter scale, baseline, measured counter
    // seconds, offset and previous timestamp remain intact.
    void reset() noexcept { stream_.reset(); }

    const EngineFrameClock& clock_state() const noexcept { return clock_; }
    const DefaultStreamAnalyzer& stream() const noexcept { return stream_; }

    std::uint32_t width() const noexcept { return stream_.width(); }
    std::uint32_t height() const noexcept { return stream_.height(); }
    std::uint64_t frame_count() const noexcept { return stream_.frame_count(); }

    bool analyze_spectrum(FrameSpectrum128& output) const noexcept {
        return stream_.analyze_spectrum(output);
    }

private:
    EngineFrameClock clock_{};
    DefaultStreamAnalyzer stream_;
};

} // namespace vibra::portable
