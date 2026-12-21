#include "vibra/f6f9_aggregation.hpp"

#include <array>
#include <cmath>
#include <limits>

namespace vibra::portable {
namespace {

constexpr std::size_t kTail = 14;

float narrow_binary32(double value) noexcept {
    // Force the rounded binary64 value to be materialized before narrowing.
    const volatile double held = value;
    return static_cast<float>(held);
}

double ordered_sum(const float* values, std::size_t count, double offset) noexcept {
    // Sequential binary64 additions, with volatile boundaries preventing
    // contraction/reassociation of the observed summation order.
    volatile double sum = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        const double term = static_cast<double>(values[i]) - offset;
        sum = sum + term;
    }
    return sum;
}

float median_binary32(const float* values, std::size_t count) noexcept {
    std::array<float, kTail> ordered{};
    for (std::size_t i = 0; i < count; ++i) ordered[i] = values[i];
    for (std::size_t i = 1; i < count; ++i) {
        const float value = ordered[i];
        std::size_t j = i;
        while (j > 0 && value < ordered[j - 1]) {
            ordered[j] = ordered[j - 1];
            --j;
        }
        ordered[j] = value;
    }
    const double lower = static_cast<double>(ordered[count / 2 - 1]);
    const double upper = static_cast<double>(ordered[count / 2]);
    // R77 observed binary32 addss followed by multiplication by binary32 0.5.
    // Rounding the sum to binary32 first is not the same as one final
    // narrowing of a binary64 sum/division.
    const float sum = narrow_binary32(lower + upper);
    return narrow_binary32(static_cast<double>(sum) * 0.5);
}

float population_sigma_binary32(const float* values, std::size_t count) noexcept {
    const double n = static_cast<double>(count);
    // R77 observed the mean rounded to binary32 before the centered pass.
    const float mean = narrow_binary32(ordered_sum(values, count, 0.0) / n);
    if (!std::isfinite(mean)) return std::numeric_limits<float>::quiet_NaN();
    volatile double squares = 0.0;
    for (std::size_t i = 0; i < count; ++i) {
        // Each squared term uses binary32 subss first, then binary64 square
        // and accumulation. A binary64 centering path can differ by one final
        // binary32 ULP; the additional self-test vector below covers that.
        const float difference =
            narrow_binary32(static_cast<double>(values[i]) - static_cast<double>(mean));
        // Materialize the square before accumulation; do not contract an FMA.
        volatile double square = static_cast<double>(difference) * static_cast<double>(difference);
        squares = squares + square;
    }
    return narrow_binary32(std::sqrt(static_cast<double>(squares) / n));
}

bool compute_group(const float* raw_f6, const float* raw_f9, std::size_t count,
                   F6F9GroupResult& result) noexcept {
    F6F9GroupResult computed;
    computed.f6.m = median_binary32(raw_f6, count);
    computed.f6.s = population_sigma_binary32(raw_f6, count);
    if (!std::isfinite(computed.f6.m) || !std::isfinite(computed.f6.s) ||
        computed.f6.m <= 0.0f || computed.f6.s < 0.0f) {
        return false;
    }
    computed.f6.vi = narrow_binary32(static_cast<double>(computed.f6.s) /
                                     static_cast<double>(computed.f6.m));
    // R81: mapped F6 report sigma -> mulss(..., 10.0f) -> minss(..., 1.0f).
    // The binary32 sigma and 10 are exact in binary64, so one final narrowing
    // equals the native binary32 multiply (for finite or overflowing input).
    // The native special branch saturates; it does not reject a large sigma.
    const float scaled_f9 = narrow_binary32(10.0 * static_cast<double>(computed.f6.s));
    computed.f9.m = scaled_f9 < 1.0f ? scaled_f9 : 1.0f;
    computed.f9.s = population_sigma_binary32(raw_f9, count);
    if (!std::isfinite(computed.f9.m) || !std::isfinite(computed.f9.s) ||
        computed.f9.m <= 0.0f) {
        return false;
    }
    computed.f9.vi = narrow_binary32(static_cast<double>(computed.f9.s) /
                                     static_cast<double>(computed.f9.m));
    const float outputs[] = {computed.f6.m, computed.f6.s, computed.f6.vi,
                             computed.f9.m, computed.f9.s, computed.f9.vi};
    for (const float value : outputs) {
        if (!std::isfinite(value)) return false;
    }
    result = computed;
    return true;
}

bool valid_inputs(const float* values, std::size_t count) noexcept {
    if (values == nullptr || count < kTail) return false;
    for (std::size_t i = 0; i < count; ++i) {
        if (!std::isfinite(values[i]) || values[i] <= 0.0f) return false;
    }
    return true;
}

}  // namespace

bool aggregate_observed_f6f9(const float* raw_f6, std::size_t f6_count,
                             const float* raw_f9, std::size_t f9_count,
                             F6F9AggregationResult& result) noexcept {
    static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559 &&
                      std::numeric_limits<float>::digits == 24,
                  "observed binary32 arithmetic is required");
    static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559 &&
                      std::numeric_limits<double>::digits == 53,
                  "observed binary64 intermediates are required");
    if (!valid_inputs(raw_f6, f6_count) || !valid_inputs(raw_f9, f9_count)) {
        return false;
    }
    std::array<float, kTail> f6_tail{};
    std::array<float, kTail> f9_tail{};
    for (std::size_t i = 0; i < kTail; ++i) {
        f6_tail[i] = raw_f6[f6_count - kTail + i];
        f9_tail[i] = raw_f9[f9_count - kTail + i];
    }
    F6F9AggregationResult computed;
    // M: newest 14. M1: oldest four within that tail. M2: newest ten.
    if (!compute_group(f6_tail.data(), f9_tail.data(), kTail, computed.m) ||
        !compute_group(f6_tail.data(), f9_tail.data(), 4, computed.m1) ||
        !compute_group(f6_tail.data() + 4, f9_tail.data() + 4, 10, computed.m2)) {
        return false;
    }
    result = computed;
    return true;
}

}  // namespace vibra::portable
