#include "vibra/index_state.hpp"

#include <cstdint>
#include <cstring>

namespace vibra::portable {
namespace {

constexpr std::int32_t kInt32MinValue = INT32_MIN;

std::uint32_t Bits(std::int32_t value) noexcept {
    std::uint32_t result;
    static_assert(sizeof(result) == sizeof(value), "int32 bit width");
    std::memcpy(&result, &value, sizeof(result));
    return result;
}

std::int32_t Signed(std::uint32_t bits) noexcept {
    std::int32_t result;
    std::memcpy(&result, &bits, sizeof(result));
    return result;
}

// Signed division, truncated toward zero.  int64_t avoids C++ signed-overflow
// UB for every nontrapping pair, including INT32_MIN / 1 and INT32_MIN / -1
// (the latter is rejected before this helper is called).
std::int32_t TruncDiv(std::int32_t numerator, std::int32_t denominator) noexcept {
    return static_cast<std::int32_t>(static_cast<std::int64_t>(numerator) /
                                     static_cast<std::int64_t>(denominator));
}

WeightedIndexState Rejected(WeightedIndexStateStatus status) noexcept {
    return WeightedIndexState{0, 0, status};
}

struct WeightedValue {
    std::int32_t value;
    bool zero_sum;
    bool division_overflow;
};

// Local-index weighted mean on a contiguous piece.  The two sums and the
// products i*x are intentionally unsigned modulo 2^32, matching native
// 32-bit add/imul/lea instructions.  No hardware idiv is executed.
WeightedValue Weighted(const std::int32_t* values, std::int32_t length) noexcept {
    std::uint32_t total = 0;
    std::uint32_t weighted_total = 0;
    for (std::int32_t i = 0; i < length; ++i) {
        const std::uint32_t term = Bits(values[i]);
        total += term;
        weighted_total += static_cast<std::uint32_t>(i) * term;
    }
    if (total == 0) {
        // Native test esi,esi; je direct-zero epilogue: trunc(length / 2).
        // For nonnegative length this is also native cdq/sub/sar semantics.
        return WeightedValue{length / 2, true, false};
    }
    const std::int32_t numerator = Signed(weighted_total);
    const std::int32_t denominator = Signed(total);
    if (denominator == -1 && numerator == kInt32MinValue) {
        return WeightedValue{0, false, true};
    }
    return WeightedValue{TruncDiv(numerator, denominator), false, false};
}

bool WeightedWithOverflow(const std::int32_t* values, std::int32_t length,
                          std::int32_t& value) noexcept {
    const WeightedValue result = Weighted(values, length);
    if (result.division_overflow) {
        return true;
    }
    value = result.value;
    return false;
}

// Native wrap32(left + right + position + 1), reinterpreted as signed, then
// divided by two with truncation toward zero (not arithmetic shift).
std::int32_t Combine(std::int32_t left, std::int32_t right,
                     std::int32_t position) noexcept {
    const std::uint32_t raw = Bits(left) + Bits(right) + Bits(position) + 1u;
    const std::int32_t signed_raw = Signed(raw);
    return static_cast<std::int32_t>(static_cast<std::int64_t>(signed_raw) / 2);
}

}  // namespace

WeightedIndexState weighted_index_state_i32(
    const std::int32_t* values, std::int32_t count, std::int32_t initial,
    std::int32_t counter) noexcept {
    // 0x385F05: the native entry compares only counter with 10 and returns
    // initial before inspecting count, position, or the array pointer.
    if (counter > kWeightedIndexCounterStop) {
        return WeightedIndexState{initial, counter, WeightedIndexStateStatus::ok};
    }
    if (count < 0) {
        return Rejected(WeightedIndexStateStatus::invalid_count);
    }
    if (count == 0) {
        if (initial > 0) {
            return Rejected(WeightedIndexStateStatus::invalid_initial);
        }
        if (counter < kWeightedIndexMinCounter) {
            return Rejected(WeightedIndexStateStatus::unsupported_counter);
        }
        return WeightedIndexState{0, counter, WeightedIndexStateStatus::ok};
    }
    if (values == nullptr) {
        return Rejected(WeightedIndexStateStatus::null_values);
    }
    // Negative initial values are the native direct-weighted selector.  Only
    // a nonnegative initial outside [0, count] needs an API-only rejection.
    if (initial > count) {
        return Rejected(WeightedIndexStateStatus::invalid_initial);
    }
    if (counter < kWeightedIndexMinCounter) {
        return Rejected(WeightedIndexStateStatus::unsupported_counter);
    }

    std::int32_t position = initial;
    std::int32_t state = counter;
    for (;;) {
        if (position < 0) {
            // A weighted call occupies this iteration.  Its zero-sum path
            // returns directly even when state >= 0, without incrementing
            // state and without re-entering the split branch.
            const WeightedValue direct = Weighted(values, count);
            if (direct.division_overflow) {
                return Rejected(WeightedIndexStateStatus::division_overflow);
            }
            position = direct.value;
            if (direct.zero_sum || state < 0) {
                return WeightedIndexState{position, state,
                                          WeightedIndexStateStatus::ok};
            }
        } else {
            // A positive out-of-range position is safe only when it is the
            // final budget-exhausted result, never as the next array index.
            if (position > count) {
                return Rejected(
                    WeightedIndexStateStatus::unsafe_intermediate_position);
            }
            std::int32_t left = 0;
            std::int32_t right = 0;
            if (WeightedWithOverflow(values, position, left) ||
                WeightedWithOverflow(values + position, count - position,
                                     right)) {
                return Rejected(WeightedIndexStateStatus::division_overflow);
            }
            const std::int32_t next = Combine(left, right, position);
            if (next == position) {
                // Native fixed-point branch skips the counter increment.
                return WeightedIndexState{position, state,
                                          WeightedIndexStateStatus::ok};
            }
            position = next;
        }

        // inc r12d after either nonzero weighted output (with state >= 0) or
        // a changed split result.  Within the accepted counter domain this
        // stays in signed range and increases strictly toward the stop.
        state = Signed(Bits(state) + 1u);
        if (state > kWeightedIndexCounterStop) {
            return WeightedIndexState{position, state,
                                      WeightedIndexStateStatus::ok};
        }
    }
}

}  // namespace vibra::portable
