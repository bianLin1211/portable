#include "vibra/engine_clock.hpp"
#include "vibra/frame.hpp"
#include "vibra/platform_clock.hpp"
#include "vibra/timed_default_stream.hpp"

#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <optional>
#include <vector>

int main() {
    using vibra::portable::PlatformCounterReading;
    {
        const PlatformCounterReading invalid{7, 9};
        PlatformCounterReading out = invalid;
        bool arithmetic = vibra::portable::compose_posix_monotonic_counter(
            0, 0, out);
        arithmetic = arithmetic && out.ticks == 0 &&
                     out.frequency_hz == 1000000000LL;
        out = invalid;
        arithmetic = vibra::portable::compose_posix_monotonic_counter(
            1, 234, out) && arithmetic;
        arithmetic = arithmetic && out.ticks == 1000000234LL &&
                     out.frequency_hz == 1000000000LL;
        const std::int64_t max_seconds = 9223372036LL;
        const std::int64_t max_nanoseconds = 854775807LL;
        out = invalid;
        arithmetic = vibra::portable::compose_posix_monotonic_counter(
            max_seconds, max_nanoseconds, out) && arithmetic;
        arithmetic = arithmetic && out.ticks ==
                         std::numeric_limits<std::int64_t>::max() &&
                     out.frequency_hz == 1000000000LL;
        const std::int64_t bad_seconds[] = {-1, 0, 0, 0, 9223372037LL,
            std::numeric_limits<std::int64_t>::min(),
            std::numeric_limits<std::int64_t>::max()};
        const std::int64_t bad_nanoseconds[] = {0, -1, 1000000000LL,
            std::numeric_limits<std::int64_t>::max(), 0, 0, 0};
        // Each rejected case must also clear a previously nonzero output.
        for (std::size_t i = 0; i < sizeof(bad_seconds) /
                                         sizeof(bad_seconds[0]); ++i) {
            out = invalid;
            arithmetic = !vibra::portable::compose_posix_monotonic_counter(
                              bad_seconds[i], bad_nanoseconds[i], out) &&
                         arithmetic;
            arithmetic = arithmetic && out.ticks == 0 &&
                         out.frequency_hz == 0;
        }
        out = invalid;
        arithmetic = !vibra::portable::compose_posix_monotonic_counter(
                         max_seconds, max_nanoseconds + 1, out) &&
                     arithmetic && out.ticks == 0 &&
                     out.frequency_hz == 0;
        if (!arithmetic) {
            std::cerr << "FAIL platform_clock POSIX nanosecond composition "
                         "contract\n";
            return 1;
        }
    }
#if !defined(_WIN32) && !defined(__unix__) && !defined(__APPLE__)
    PlatformCounterReading unsupported;
    unsupported.ticks = 7;
    const bool contract =
        !vibra::portable::read_platform_counter(unsupported) &&
        unsupported.ticks == 0 && unsupported.frequency_hz == 0;
    std::cout << (contract ? "PASS " : "FAIL ")
              << "platform_clock unsupported_contract=true\n";
    return contract ? 0 : 1;
#else
    PlatformCounterReading first;
    PlatformCounterReading second;
    bool ok = vibra::portable::read_platform_counter(first);
    ok = ok && vibra::portable::read_platform_counter(second);
    ok = ok && first.frequency_hz > 0 &&
         second.frequency_hz == first.frequency_hz;
    ok = ok && first.ticks > 0 && second.ticks >= first.ticks;
    if (!ok) {
        std::cerr << "FAIL platform_clock native read contract\n";
        return 1;
    }

    // The adapter yields raw host counter units. Feed a real reading to the
    // already native-vector-verified kernel and check the first-anchor rule.
    const double frequency = static_cast<double>(first.frequency_hz);
    vibra::portable::EngineFrameClock clock;
    vibra::portable::initialize_engine_frame_clock(clock, frequency, 0.0);
    const double elapsed = vibra::portable::advance_engine_frame_clock(
        clock, first.ticks, 0.0);
    const double expected =
        static_cast<double>(first.ticks) / frequency;
    ok = std::isfinite(elapsed) && elapsed == expected &&
         clock.measured_counter_seconds == expected &&
         clock.offset_seconds == expected && clock.elapsed_seconds == expected;

    // Exercise the public integration using two live readings as the startup
    // seed and first-frame host counter. The frame timestamp is an input from
    // the media host; this test deliberately does not derive it from the clock.
    vibra::portable::TimedDefaultStreamAnalyzer timed(32, 8, frequency, 0.0);
    if (ok) ok = timed.start_engine(first.ticks, 0.0);
    std::vector<unsigned char> pixels(32 * 8 * 3, 0);
    auto frame = vibra::portable::Bgr24Frame::copy(
        pixels.data(), pixels.size(), 32, 8);
    ok = ok && frame.has_value();
    std::optional<vibra::portable::DefaultStreamFrame> published;
    if (ok) published = timed.push(*frame, second.ticks, 1.0);
    ok = ok && published.has_value() && timed.frame_count() == 1 &&
         timed.clock_state().measured_counter_seconds ==
             static_cast<double>(second.ticks) / frequency &&
         std::isfinite(timed.clock_state().elapsed_seconds) &&
         published->f1x_ratio == 0.0f && !published->period_publication;
    if (!ok) {
        std::cerr << "FAIL platform_clock kernel or live stream integration\n";
        return 1;
    }
    std::cout << "PASS platform_clock ticks=" << first.ticks
              << " frequency_hz=" << first.frequency_hz
              << " posix_tick_bounds=true posix_invalid_clears=true "
                 "monotonic_reads=true engine_anchor=true "
                 "timed_stream_smoke=true\n";
    return 0;
#endif
}
