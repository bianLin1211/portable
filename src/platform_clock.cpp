#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif

#include "vibra/platform_clock.hpp"

#include <limits>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#elif defined(__unix__) || defined(__APPLE__)
#include <time.h>
#endif

namespace vibra::portable {

bool compose_posix_monotonic_counter(std::int64_t seconds,
                                     std::int64_t nanoseconds,
                                     PlatformCounterReading& output) noexcept {
    output = PlatformCounterReading{};
    constexpr std::int64_t kNanosecondsPerSecond = 1000000000LL;
    constexpr std::int64_t kMaximumTicks =
        std::numeric_limits<std::int64_t>::max();
    if (seconds < 0 || nanoseconds < 0 ||
        nanoseconds >= kNanosecondsPerSecond) {
        return false;
    }
    // Check the final sum, not only seconds * scale. For seconds equal to
    // MAX / scale the product fits while an otherwise valid sub-second part
    // can still carry the result beyond INT64_MAX.
    if (seconds > kMaximumTicks / kNanosecondsPerSecond ||
        nanoseconds > kMaximumTicks - seconds * kNanosecondsPerSecond) {
        return false;
    }
    output.ticks = seconds * kNanosecondsPerSecond + nanoseconds;
    output.frequency_hz = kNanosecondsPerSecond;
    return true;
}

bool read_platform_counter(PlatformCounterReading& output) noexcept {
    output = PlatformCounterReading{};
#if defined(_WIN32)
    LARGE_INTEGER frequency{};
    LARGE_INTEGER ticks{};
    if (!QueryPerformanceFrequency(&frequency) || frequency.QuadPart <= 0 ||
        !QueryPerformanceCounter(&ticks)) {
        return false;
    }
    output.ticks = static_cast<std::int64_t>(ticks.QuadPart);
    output.frequency_hz = static_cast<std::int64_t>(frequency.QuadPart);
    return true;
#elif defined(__unix__) || defined(__APPLE__)
#if defined(CLOCK_MONOTONIC)
    timespec now{};
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return false;
    return compose_posix_monotonic_counter(
        static_cast<std::int64_t>(now.tv_sec),
        static_cast<std::int64_t>(now.tv_nsec), output);
#else
    return false;
#endif
#else
    return false;
#endif
}

}  // namespace vibra::portable
