#include "vibra/native_report_histogram.hpp"

#include <cmath>
#include <cstring>
#include <limits>
#include <new>

namespace vibra::portable {
namespace {

constexpr std::size_t kBinCount = 256;

std::int16_t low_word_as_i16(std::int32_t value) noexcept {
    const auto bits = static_cast<std::uint16_t>(static_cast<std::uint32_t>(value));
    std::int16_t result;
    static_assert(sizeof(result) == sizeof(bits));
    std::memcpy(&result, &bits, sizeof(result));
    return result;
}

bool native_histogram_f_entries_impl(const float* samples, std::size_t count,
                                     std::int32_t base_index, bool accumulate,
                                     NativeHistogramEntry256& result) noexcept {
    if (!accumulate) {
        result = {};
    }
    if (samples == nullptr || count == 0 ||
        count > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) ||
        base_index < 0 ||
        count > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max() - base_index)) {
        return false;
    }

    NativeHistogramEntry256 candidate{};
    if (accumulate) {
        candidate.counts = result.counts;
    }
    candidate.maximum = samples[0];
    candidate.maximum_index = base_index;
    volatile float sum = 0.0f;
    for (std::size_t i = 0; i < count; ++i) {
        const float sample = samples[i];
        if (!std::isfinite(sample)) {
            return false;
        }
        const volatile float biased = sample + 0.5f;
        if (!(biased >= -2147483648.0f && biased < 2147483648.0f)) {
            return false;
        }
        const std::int32_t rounded = static_cast<std::int32_t>(biased);
        if (rounded != 0) {
            sum = sum + biased;
            if (!std::isfinite(sum)) {
                return false;
            }
            if (candidate.maximum <= biased) {
                candidate.maximum = biased;
                candidate.maximum_index = base_index + static_cast<std::int32_t>(i);
            }
            const std::uint32_t bin = rounded < 0 ? 0u :
                (rounded > 255 ? 255u : static_cast<std::uint32_t>(rounded));
            ++candidate.counts[bin];
            ++candidate.processed;
        }
    }
    candidate.sum = sum;
    result = candidate;
    return true;
}

bool native_histogram_n_entries_impl(const float* samples, std::size_t count,
                                     bool accumulate,
                                     NativeHistogramEntry256& result) noexcept {
    if (!accumulate) {
        result = {};
    }
    if (samples == nullptr || count == 0 ||
        count > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return false;
    }

    NativeHistogramEntry256 candidate{};
    if (accumulate) {
        candidate = result;
    }
    for (std::size_t i = 0; i < count; ++i) {
        // With the native process's default nearest-even mode this matches
        // vcvtps2dq. NaNs, infinities and out-of-range values produce the
        // integer indefinite value 0x80000000, whose low word is zero.
        const float integral = std::nearbyintf(samples[i]);
        std::int32_t widened;
        if (std::isfinite(integral) && integral >= -2147483648.0f &&
            integral < 2147483648.0f) {
            widened = static_cast<std::int32_t>(integral);
        } else {
            widened = std::numeric_limits<std::int32_t>::min();
        }
        const std::int16_t word = low_word_as_i16(widened);
        if (word < 0) {
            return false;
        }
        ++candidate.counts[word > 255 ? 255 : static_cast<std::uint16_t>(word)];
    }
    result = candidate;
    return true;
}

}  // namespace

bool native_histogram_f_entries(const float* samples, std::size_t count,
                                std::int32_t base_index,
                                NativeHistogramEntry256& result) noexcept {
    return native_histogram_f_entries_impl(samples, count, base_index, false, result);
}

bool native_histogram_f_entries_accumulate(const float* samples, std::size_t count,
                                           std::int32_t base_index,
                                           NativeHistogramEntry256& result) noexcept {
    return native_histogram_f_entries_impl(samples, count, base_index, true, result);
}

bool native_histogram_n_entries(const float* samples, std::size_t count,
                                NativeHistogramEntry256& result) noexcept {
    return native_histogram_n_entries_impl(samples, count, false, result);
}

bool native_histogram_n_entries_accumulate(const float* samples, std::size_t count,
                                           NativeHistogramEntry256& result) noexcept {
    return native_histogram_n_entries_impl(samples, count, true, result);
}

}  // namespace vibra::portable
