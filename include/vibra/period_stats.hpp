#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace vibra::portable {

// Scalar reconstruction of the V10 frequency-statistics processor
// (engine + 0x9e188).  The input is a scalar time-series sample, not a
// spectrum, frame, or histogram.  Float helpers deliberately round every
// operation to float; no FMA contraction or reassociation is permitted.
struct PeriodBiquadTaps {
    float a0 = 0.0f;
    float a1 = 0.0f;
    float a2 = 0.0f;
    // Native wrapper offsets +0x24/+0x28.  Both coefficients are subtracted
    // in the recurrence: y3/y2 use the signs stored in the native cache.
    // The observed enabled stage has b1 = -1.1429805f, b2 = 0.4128016f;
    // they are not the positive feedback magnitudes of a textbook biquad.
    float b1 = 0.0f;
    float b2 = 0.0f;
};

struct PeriodBiquadState {
    float x1 = 0.0f;
    float x2 = 0.0f;
    float y1 = 0.0f;
    float y2 = 0.0f;
};

float period_biquad_step(float input, const PeriodBiquadTaps& taps,
                         PeriodBiquadState& state) noexcept;

// A missing/disabled native filter returns its input unchanged.  The
// coefficients observed for the enabled second stage are exposed by the
// caller, rather than hidden as OS-specific configuration data.
struct PeriodWindowMoments {
    float mean = 0.0f;
    float stddev = 0.0f;
    std::uint32_t valid = 0;
};

// Native sentinel FLT_MAX denotes an unused ring entry.  Values != sentinel
// participate; accumulation order is memory order 0..count-1.  This is the
// population deviation (divide by N), not the sample deviation (N-1).
PeriodWindowMoments period_window_moments(const float* values,
                                          std::size_t count) noexcept;

// The native processor has two 100-float rings sharing one sum/count/next
// cursor.  Every appended signal sample advances the cursor twice:
//   mean1 = insert(ring1, period_or_sentinel);
//   mean2 = insert(ring2, mean1);
// The first mean is native F6; F7 is ring1 population deviation, F8 is the
// accepted interpolated crossing period, and F9 is ring2 deviation*10 capped
// at one.  The second insertion's return is not a published statistic.
class PeriodStatBank100 final {
public:
    static constexpr std::size_t capacity = 100;

    PeriodStatBank100() noexcept;
    PeriodStatBank100(const PeriodStatBank100&) = default;
    PeriodStatBank100(PeriodStatBank100&&) noexcept = default;
    PeriodStatBank100& operator=(const PeriodStatBank100&) = default;
    PeriodStatBank100& operator=(PeriodStatBank100&&) noexcept = default;
    ~PeriodStatBank100() = default;
    void reset() noexcept;

    // Start an empty bank at another physical cursor.  This is useful when a
    // caller attaches to an already-running native processor: R68 entered the
    // captured AVX path at physical cursor 92, not zero.  The seed changes
    // only where subsequent writes land; the arrays, shared sum and counters
    // are reset exactly as in the no-argument overload.  Values at or beyond
    // capacity wrap modulo capacity.
    void reset(std::uint32_t initial_cursor) noexcept {
        reset();
        next_ = initial_cursor % static_cast<std::uint32_t>(capacity);
    }

    // Returns the shared accumulator's mean after that insertion, or zero
    // when no valid values are present.  The second call's return is not a
    // published statistic.
    float insert_first(float value) noexcept;
    float insert_second(float value) noexcept;

    // Read-only on-demand views of the two banks.  Both scans start at
    // physical element zero and advance in memory order, regardless of the
    // current write cursor.  The arithmetic is the binary32, ddof=0 order in
    // period_window_moments; these methods do not update any bank state.
    PeriodWindowMoments first_moments() const noexcept {
        return period_window_moments(first_.data(), capacity);
    }
    PeriodWindowMoments second_moments() const noexcept {
        return period_window_moments(second_.data(), capacity);
    }

    // The second bank's population deviation multiplied by binary32(10) and
    // capped at binary32(1).  It is a computed value, not a cached reading.
    float clamped_ten_times_second_stddev() const noexcept {
        volatile float product = second_moments().stddev * 10.0f;
        return product <= 1.0f ? static_cast<float>(product) : 1.0f;
    }

    const std::array<float, capacity>& first_values() const noexcept {
        return first_;
    }
    const std::array<float, capacity>& second_values() const noexcept {
        return second_;
    }
    std::uint32_t next_index() const noexcept { return next_; }
    std::uint32_t total_writes() const noexcept { return total_writes_; }
    std::uint32_t valid_count() const noexcept { return valid_count_; }
    float shared_sum() const noexcept { return shared_sum_; }

private:
    float insert(std::array<float, capacity>& ring, float value) noexcept;

    std::array<float, capacity> first_{};
    std::array<float, capacity> second_{};
    std::uint32_t next_ = 0;
    std::uint32_t total_writes_ = 0;
    std::uint32_t valid_count_ = 0;
    float shared_sum_ = 0.0f;
};

struct PeriodTrackerState {
    PeriodBiquadState filter{};
    PeriodStatBank100 bank{};
    float last_filtered = 0.0f;
    double previous_zero_time = 0.0;
    double previous_sample_time = 0.0;
};

struct PeriodPublication {
    float f6 = 0.0f;
    float f7 = 0.0f;
    float f8 = 0.0f;
    float f9 = 0.0f;
};

// Reset the complete scalar tracker.  The filter state returns to zero and
// elapsed_seconds seeds the zero-crossing origin (native engine seconds).
// Coefficients are configuration, supplied separately to each update.
void reset_period_tracker(PeriodTrackerState& state,
                          double elapsed_seconds) noexcept;

// Reset only the publication/window state, retaining the enabled filter's
// history. Native boundary traces show the next sample continuing the same
// biquad state while the shift register, last filtered value, crossing origin
// and sample time are reset. The default stream calls this once when its
// supplied engine clock is about 100 ms past the first ProcDT sample.
// elapsed_seconds
// seeds the new crossing origin; the next accepted invocation still enforces
// its normal timestamp inequality.
void reset_period_statistics(PeriodTrackerState& state,
                             double elapsed_seconds) noexcept;

// One native processor invocation.  Returns F6/F7/F8/F9 only when a
// negative-to-positive zero crossing was accepted and published.  Otherwise
// it inserts missing-value sentinels and returns nullopt, leaving the last
// published values unchanged.  Timestamps must be monotonic engine seconds.
std::optional<PeriodPublication> update_period_tracker(
    PeriodTrackerState& state, const PeriodBiquadTaps& taps, float input,
    double elapsed_seconds) noexcept;

} // namespace vibra::portable
