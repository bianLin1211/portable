#pragma once

#include <cstddef>

namespace vibra::portable {

// Native V10 CStatFFTW state exposes two frequency-band statistics.
// The input is the native float spectrum held by the FFT worker, not raw
// pixels. Only the indices below count/2 participate in this kernel.
struct SpectrumTension {
    float f5x = 0.0f;
    float high_to_low_ratio = 0.0f;
};

SpectrumTension spectrum_tension(const float* spectrum, std::size_t count) noexcept;

} // namespace vibra::portable
