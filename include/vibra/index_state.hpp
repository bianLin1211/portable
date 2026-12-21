#ifndef VIBRA_PORTABLE_INDEX_STATE_HPP
#define VIBRA_PORTABLE_INDEX_STATE_HPP

#include <cstdint>

namespace vibra::portable {

// Public result codes of the checked, portable state machine.  These are not
// status values returned by ViEngine.dll (the native function returns only an
// int32_t and reports arithmetic faults through hardware exceptions).
enum class WeightedIndexStateStatus : std::int32_t {
    ok = 0,
    unsupported_counter = 1,
    invalid_count = 2,
    null_values = 3,
    invalid_initial = 4,
    unsafe_intermediate_position = 5,
    division_overflow = 6,
};

// On ok: value is the observed native return value and final_counter is the
// modeled native internal counter at the epilogue.  The original ABI returns
// only value; final_counter is an additive state output, not an ABI field.  On
// any error both numeric fields are zero and only status is meaningful.
struct WeightedIndexState {
    std::int32_t value;
    std::int32_t final_counter;
    WeightedIndexStateStatus status;
};

inline constexpr std::int32_t kWeightedIndexCounterStop = 10;
inline constexpr std::int32_t kWeightedIndexMinCounter = -128;

// Checked value-level reconstruction of ViEngine.dll x64 RVA 0x385ED0.
//
// Accepted domain:
//   * counter > 10: immediate no-op for every pointer/count/initial; the
//     array is not read and value == initial, final_counter == counter.
//   * otherwise count == 0: accepted for initial <= 0 (values is ignored).
//     A negative initial selects the empty weighted call, which returns zero;
//     a positive initial is outside the supported domain.
//   * otherwise count > 0: values != nullptr.  Any negative initial selects
//     direct weighted mode.  A nonnegative initial must be in [0, count].
//   * otherwise kMinCounter <= counter <= 10.  Values are any int32_t bit
//     patterns.  A completed call is read-only in values.
//
// On ok the returned value may be negative or greater than count, notably
// when the iteration budget is exhausted.  It is not guaranteed to be a
// usable array index.  Argument-domain rejections that precede evaluation do
// not access the array; a division_overflow may be reported only after a
// weighted scan has read it.  Every rejected call leaves the array unchanged.
//
// For the supported finite-counter domain, at most 139 iterations can run and
// each weighted evaluation reads at most count elements.  The module does not
// allocate memory and does not clamp or cap the modeled result for speed.
[[nodiscard]] WeightedIndexState weighted_index_state_i32(
    const std::int32_t* values,
    std::int32_t count,
    std::int32_t initial,
    std::int32_t counter) noexcept;

}  // namespace vibra::portable

#endif
