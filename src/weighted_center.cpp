#include "vibra/weighted_center.hpp"

#include <cmath>
#include <cstring>
#include <limits>

namespace vibra::portable {
namespace {

bool weighted_center_impl(const float* values, std::int32_t count,
                          std::int32_t initial, std::int32_t iteration,
                          std::int32_t& result) noexcept {
    if (count < 0 || (count > 0 && values == nullptr)) {
        return false;
    }
    if (iteration > 10) {
        result = initial;
        return true;
    }
    if (initial >= 0 && initial > count) {
        return false;
    }

    if (initial < 0) {
        volatile float total = 0.0f;
        volatile float weighted = 0.0f;
        for (std::int32_t i = 0; i < count; ++i) {
            const float value = values[i];
            if (!std::isfinite(value) || value < 0.0f) {
                return false;
            }
            total = total + value;
            if (!std::isfinite(total)) {
                return false;
            }
            const volatile float index = static_cast<float>(i);
            const volatile float term = index * value;
            weighted = weighted + term;
            if (!std::isfinite(weighted)) {
                return false;
            }
        }
        if (total == 0.0f) {
            initial = count / 2;
        } else {
            const volatile float quotient = weighted / total;
            const volatile float biased = quotient + 0.5f;
            if (!std::isfinite(biased) || biased < 0.0f ||
                biased >= 2147483648.0f) {
                return false;
            }
            initial = static_cast<std::int32_t>(biased);
            if (initial < 0 || initial > count) {
                return false;
            }
        }
        if (iteration < 0) {
            result = initial;
            return true;
        }
        ++iteration;
        if (iteration > 10) {
            result = initial;
            return true;
        }
    }

    for (;;) {
        std::int32_t left = 0;
        std::int32_t right = 0;
        if (!weighted_center_impl(values, initial, -1, -1, left)) {
            return false;
        }
        const float* const tail = initial == 0 ? values : values + initial;
        if (!weighted_center_impl(tail, count - initial, -1, -1, right)) {
            return false;
        }
        const std::uint32_t sum =
            static_cast<std::uint32_t>(right) + 1u +
            static_cast<std::uint32_t>(left) +
            static_cast<std::uint32_t>(initial);
        std::int32_t signed_sum;
        std::memcpy(&signed_sum, &sum, sizeof(sum));
        const std::int32_t next =
            static_cast<std::int32_t>(static_cast<std::int64_t>(signed_sum) / 2);
        if (next < 0 || next > count) {
            return false;
        }
        if (next == initial) {
            result = initial;
            return true;
        }
        initial = next;
        ++iteration;
        if (iteration > 10) {
            result = initial;
            return true;
        }
    }
}

}  // namespace

bool weighted_index_center_f32(const float* values, std::int32_t count,
                               std::int32_t initial, std::int32_t iteration,
                               std::int32_t& result) noexcept {
    std::int32_t computed = 0;
    if (!weighted_center_impl(values, count, initial, iteration, computed)) {
        return false;
    }
    result = computed;
    return true;
}

}  // namespace vibra::portable
