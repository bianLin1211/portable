#pragma once

#include <array>
#include <cstddef>

namespace vibra::portable {

// Circular history consumed by the native 128-point FFT worker.
//
// In the captured default stream, the first accepted F1X ratio primes all
// 128 slots and advances rotation to 1. Each subsequent ratio is written at
// rotation modulo 128, then rotation advances. Thus rotation is also the
// circular starting offset consumed by analyze_frame_spectrum_128().
//
// The warm-up ordering is part of the observed native pipeline: the first
// call of f1x_statistics() initializes temporal state, and the following
// published ratios are the ones present in the native FFT history. This type
// accepts already-published ratios; it does not compute them or decide which
// frame is warm-up.
struct F1xRatioRing128 {
    std::array<float, 128> samples{};
    std::size_t rotation = 0;
    bool primed = false;
};

// Clear all history. A pushed value after reset primes every slot.
void reset_f1x_ratio_ring(F1xRatioRing128& ring) noexcept;

// Insert one published F1X release ratio. Binary32 bits are preserved.
// Rotation is kept modulo 128; an empty ring is primed as described above.
void push_f1x_ratio(F1xRatioRing128& ring, float ratio) noexcept;

}  // namespace vibra::portable
