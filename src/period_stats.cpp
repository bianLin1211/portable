#include "vibra/period_stats.hpp"

#include <cfloat>
#include <cmath>
#include <cstring>

namespace vibra::portable {
namespace {

float add_f(float a, float b) noexcept {
    volatile float result = a + b;
    return result;
}

float sub_f(float a, float b) noexcept {
    volatile float result = a - b;
    return result;
}

float mul_f(float a, float b) noexcept {
    volatile float result = a * b;
    return result;
}

float div_f(float a, float b) noexcept {
    volatile float result = a / b;
    return result;
}

double add_d(double a, double b) noexcept {
    volatile double result = a + b;
    return result;
}

double sub_d(double a, double b) noexcept {
    volatile double result = a - b;
    return result;
}

double mul_d(double a, double b) noexcept {
    volatile double result = a * b;
    return result;
}

bool is_missing(float value) noexcept {
    return value == FLT_MAX;
}

} // namespace

float period_biquad_step(float input, const PeriodBiquadTaps& taps,
                         PeriodBiquadState& state) noexcept {
    const float x1 = state.x1;
    const float x2 = state.x2;
    const float y1 = state.y1;
    const float y2 = state.y2;
    // Native 0x1802d5570 evaluates two difference groups and joins the
    // feed-forward head only after both products in each group.  Keeping this
    // order matters: the algebraically equivalent left-to-right recurrence
    // can differ by several ULPs after the first samples.
    const float feed = add_f(sub_f(mul_f(taps.a1, x1), mul_f(taps.b1, y1)),
                             mul_f(taps.a0, input));
    const float feedback = sub_f(mul_f(taps.a2, x2), mul_f(taps.b2, y2));
    const float y = add_f(feedback, feed);
    state.x2 = x1;
    state.x1 = input;
    state.y2 = y1;
    state.y1 = y;
    return y;
}

PeriodWindowMoments period_window_moments(const float* values,
                                          std::size_t count) noexcept {
    PeriodWindowMoments result{};
    if (!values || !count) return result;
    float sum = 0.0f;
    for (std::size_t i = 0; i < count; ++i) {
        if (!is_missing(values[i])) {
            sum = add_f(sum, values[i]);
            ++result.valid;
        }
    }
    if (!result.valid) return result;
    const float n = static_cast<float>(result.valid);
    result.mean = div_f(sum, n);
    float squared = 0.0f;
    for (std::size_t i = 0; i < count; ++i) {
        if (!is_missing(values[i])) {
            const float difference = sub_f(result.mean, values[i]);
            squared = add_f(squared, mul_f(difference, difference));
        }
    }
    result.stddev = std::sqrt(div_f(squared, n));
    return result;
}

PeriodStatBank100::PeriodStatBank100() noexcept {
    reset();
}

void PeriodStatBank100::reset() noexcept {
    first_.fill(FLT_MAX);
    second_.fill(FLT_MAX);
    next_ = 0;
    total_writes_ = 0;
    valid_count_ = 0;
    shared_sum_ = 0.0f;
}

float PeriodStatBank100::insert(std::array<float, capacity>& ring,
                                float value) noexcept {
    if (!is_missing(value)) {
        shared_sum_ = add_f(shared_sum_, value);
        ++valid_count_;
    }
    const float old = ring[next_];
    if (!is_missing(old)) {
        shared_sum_ = sub_f(shared_sum_, old);
        --valid_count_;
    }
    ring[next_] = value;
    ++total_writes_;
    next_ = (next_ + 1) % static_cast<std::uint32_t>(capacity);
    if (!valid_count_) return 0.0f;
    return div_f(shared_sum_, static_cast<float>(valid_count_));
}

float PeriodStatBank100::insert_first(float value) noexcept {
    return insert(first_, value);
}

float PeriodStatBank100::insert_second(float value) noexcept {
    return insert(second_, value);
}

void reset_period_tracker(PeriodTrackerState& state,
                          double elapsed_seconds) noexcept {
    state.filter = {};
    reset_period_statistics(state, elapsed_seconds);
}

void reset_period_statistics(PeriodTrackerState& state,
                             double elapsed_seconds) noexcept {
    state.bank.reset();
    state.last_filtered = 0.0f;
    state.previous_zero_time = elapsed_seconds;
    state.previous_sample_time = 0.0;
}

std::optional<PeriodPublication> update_period_tracker(
    PeriodTrackerState& state, const PeriodBiquadTaps& taps, float input,
    double elapsed_seconds) noexcept {
    const float filtered = period_biquad_step(input, taps, state.filter);
    if (filtered == 0.0f) {
        state.bank.insert_first(FLT_MAX);
        state.bank.insert_second(FLT_MAX);
        return std::nullopt;
    }
    const float previous = state.last_filtered;
    const double previous_zero = state.previous_zero_time;
    if (filtered <= 0.0f || previous >= 0.0f ||
        elapsed_seconds <= previous_zero) {
        if (elapsed_seconds <= previous_zero || std::isnan(previous_zero)) {
            state.previous_zero_time = elapsed_seconds;
        }
        state.bank.insert_first(FLT_MAX);
        state.bank.insert_second(FLT_MAX);
    } else {
        std::uint32_t previous_bits = 0;
        std::memcpy(&previous_bits, &previous, sizeof(previous_bits));
        previous_bits &= 0x7fffffffu;
        float magnitude = 0.0f;
        std::memcpy(&magnitude, &previous_bits, sizeof(magnitude));
        const float delta = sub_f(filtered, previous);
        const double fraction = static_cast<double>(div_f(magnitude, delta));
        // The native interpolation is anchored at the preceding sample time,
        // not at the preceding zero-crossing time.  previous_zero_time is
        // only the baseline from which the accepted period is subtracted.
        const double crossing = add_d(
            mul_d(sub_d(1.0, fraction), state.previous_sample_time),
            mul_d(fraction, elapsed_seconds));
        const float period = static_cast<float>(sub_d(crossing, previous_zero));
        const float f6 = state.bank.insert_first(period);
        state.bank.insert_second(f6);
        const PeriodWindowMoments first =
            period_window_moments(state.bank.first_values().data(),
                                  state.bank.first_values().size());
        const PeriodWindowMoments second =
            period_window_moments(state.bank.second_values().data(),
                                  state.bank.second_values().size());
        const float scaled = mul_f(second.stddev, 10.0f);
        const float f9 = scaled <= 1.0f ? scaled : 1.0f;
        state.previous_zero_time = crossing;
        state.previous_sample_time = elapsed_seconds;
        state.last_filtered = filtered;
        return PeriodPublication{f6, first.stddev, period, f9};
    }
    state.previous_sample_time = elapsed_seconds;
    state.last_filtered = filtered;
    return std::nullopt;
}

} // namespace vibra::portable
