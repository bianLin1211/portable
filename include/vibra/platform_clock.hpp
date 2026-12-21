#pragma once

#include <cstdint>

namespace vibra::portable {

// One reading from a host-provided, monotonic hardware/OS performance counter.
// The values are raw counter units, not seconds. Only differences between
// readings are meaningful; no calendar epoch or nanosecond resolution is
// promised. The caller passes ticks and the frequency to the engine clock or
// TimedDefaultStreamAnalyzer, which keep the native double arithmetic.
struct PlatformCounterReading {
    std::int64_t ticks = 0;
    std::int64_t frequency_hz = 0;
};

// Convert a POSIX CLOCK_MONOTONIC reading supplied as whole seconds and
// nanoseconds into the same raw integer-nanosecond counter units returned by
// read_platform_counter on POSIX. This is a pure arithmetic helper: it makes
// no OS call. Both arguments must be nonnegative, nanoseconds must be less
// than 1,000,000,000, and the combined signed 64-bit tick count must be
// representable (including the final nanosecond INT64_MAX). On success output
// receives ticks and frequency 1,000,000,000 Hz. On any invalid/unrepresentable
// input it returns false and clears output.
bool compose_posix_monotonic_counter(std::int64_t seconds,
                                     std::int64_t nanoseconds,
                                     PlatformCounterReading& output) noexcept;

// Windows: QueryPerformanceCounter / QueryPerformanceFrequency (QPC units).
// POSIX (Linux and other Unix-like systems): CLOCK_MONOTONIC, returned as
// integer nanoseconds with frequency 1,000,000,000 Hz. CLOCK_MONOTONIC is a
// monotonic wall-independent clock, not a claim about a specific CPU timer.
//
// Returns false and clears output on an unavailable/failed OS clock or an
// unrepresentable POSIX nanosecond count. This host adapter is separate from
// the numeric engine-clock kernel. It does not read video timestamps, sleep,
// wait for a tick, or guarantee a minimum resolution. The Windows branch is
// exercised on this host; the POSIX branch is cross-compiled for Linux but
// still requires native execution validation.
bool read_platform_counter(PlatformCounterReading& output) noexcept;

}  // namespace vibra::portable
