#include "vibra/f6f9_timed_statistics.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <vector>

namespace vibra::portable {
namespace {

float narrow_binary32(double value) noexcept {
    const volatile double held = value;
    return static_cast<float>(held);
}

bool valid_stream(const F6F9TimedSample* samples, std::size_t count) noexcept {
    if (samples == nullptr || count == 0) return false;
    for (std::size_t i = 0; i < count; ++i) {
        if (!std::isfinite(samples[i].time_seconds) ||
            !std::isfinite(samples[i].value) || samples[i].value <= 0.0f) {
            return false;
        }
        if (i != 0 && samples[i].time_seconds < samples[i - 1].time_seconds) {
            return false;
        }
    }
    return true;
}

bool compute_triple(const std::vector<float>& values,
                    F6F9TimedTriple& result) noexcept {
    try {
        const std::size_t count = values.size();
        if (count == 0) return false;
        std::vector<float> ordered(values);
        std::sort(ordered.begin(), ordered.end());
        float median = 0.0f;
        if (count % 2 == 1) {
            median = ordered[count / 2];
        } else {
            const double lower = static_cast<double>(ordered[count / 2 - 1]);
            const double upper = static_cast<double>(ordered[count / 2]);
            median = narrow_binary32((lower + upper) / 2.0);
        }

        // Sequential binary64 accumulation in chronological input order.
        volatile double sum = 0.0;
        for (const float value : values) {
            sum = sum + static_cast<double>(value);
        }
        const double mean = static_cast<double>(sum) / static_cast<double>(count);
        if (!std::isfinite(mean)) return false;
        volatile double squares = 0.0;
        for (const float value : values) {
            const double difference = static_cast<double>(value) - mean;
            volatile double square = difference * difference;
            squares = squares + square;
        }
        const double variance = static_cast<double>(squares) /
                                static_cast<double>(count);
        if (!std::isfinite(variance) || variance < 0.0) return false;
        const float sigma = narrow_binary32(std::sqrt(variance));
        if (!std::isfinite(median) || median <= 0.0f ||
            !std::isfinite(sigma) || sigma < 0.0f) {
            return false;
        }
        F6F9TimedTriple computed{median, sigma, 0.0f};
        result = computed;
        return true;
    } catch (...) {
        return false;
    }
}

bool compute_stream_window(const F6F9TimedSample* samples, std::size_t count,
                           double lower_exclusive, double upper_inclusive,
                           F6F9TimedTriple& result) noexcept {
    try {
        std::vector<float> selected;
        for (std::size_t i = 0; i < count; ++i) {
            const double time = samples[i].time_seconds;
            if (time > lower_exclusive && time <= upper_inclusive) {
                selected.push_back(samples[i].value);
            }
        }
        return compute_triple(selected, result);
    } catch (...) {
        return false;
    }
}

bool compute_group(const F6F9TimedSample* f6_samples, std::size_t f6_count,
                   const F6F9TimedSample* f9_samples, std::size_t f9_count,
                   double lower_exclusive, double upper_inclusive,
                   F6F9TimedGroup& result) noexcept {
    F6F9TimedGroup computed;
    if (!compute_stream_window(f6_samples, f6_count, lower_exclusive,
                               upper_inclusive, computed.f6) ||
        !compute_stream_window(f9_samples, f9_count, lower_exclusive,
                               upper_inclusive, computed.f9)) {
        return false;
    }
    if (!(computed.f6.s > 0.0f)) return false;
    // R81: the F9 special branch uses mulss(..., 10.0f) then minss(..., 1.0f).
    // Exact binary32 sigma times 10 narrowed once matches the native multiply.
    const float scaled_f9 = narrow_binary32(10.0 * static_cast<double>(computed.f6.s));
    computed.f9.m = scaled_f9 < 1.0f ? scaled_f9 : 1.0f;
    if (!std::isfinite(computed.f9.m) || !(computed.f9.m > 0.0f)) return false;
    computed.f6.vi = narrow_binary32(static_cast<double>(computed.f6.s) /
                                     static_cast<double>(computed.f6.m));
    computed.f9.vi = narrow_binary32(static_cast<double>(computed.f9.s) /
                                     static_cast<double>(computed.f9.m));
    const float outputs[] = {computed.f6.m, computed.f6.s, computed.f6.vi,
                             computed.f9.m, computed.f9.s, computed.f9.vi};
    for (const float value : outputs) {
        if (!std::isfinite(value) || value < 0.0f) return false;
    }
    result = computed;
    return true;
}

}  // namespace

bool aggregate_timestamped_f6f9(const F6F9TimedSample* f6_samples,
                                std::size_t f6_count,
                                const F6F9TimedSample* f9_samples,
                                std::size_t f9_count,
                                const F6F9TimeWindows& windows,
                                F6F9TimedStatisticsResult& result) noexcept {
    static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559 &&
                      std::numeric_limits<float>::digits == 24,
                  "observed binary32 arithmetic is required");
    static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559 &&
                      std::numeric_limits<double>::digits == 53,
                  "observed binary64 intermediates are required");
    if (!std::isfinite(windows.begin_seconds) ||
        !std::isfinite(windows.split_seconds) ||
        !std::isfinite(windows.end_seconds) ||
        !(windows.begin_seconds < windows.split_seconds &&
          windows.split_seconds < windows.end_seconds) ||
        !valid_stream(f6_samples, f6_count) || !valid_stream(f9_samples, f9_count)) {
        return false;
    }
    F6F9TimedStatisticsResult computed;
    if (!compute_group(f6_samples, f6_count, f9_samples, f9_count,
                       windows.begin_seconds, windows.end_seconds, computed.m) ||
        !compute_group(f6_samples, f6_count, f9_samples, f9_count,
                       windows.begin_seconds, windows.split_seconds, computed.m1) ||
        !compute_group(f6_samples, f6_count, f9_samples, f9_count,
                       windows.split_seconds, windows.end_seconds, computed.m2)) {
        return false;
    }
    result = computed;
    return true;
}

}  // namespace vibra::portable
