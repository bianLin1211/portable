#pragma once

#include "vibra/spectrum.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vibra::portable {

inline constexpr std::size_t kFrameSpectrumLength = 128;
inline constexpr std::size_t kFrameSpectrumBins = kFrameSpectrumLength / 2;
inline constexpr std::size_t kFrequencyHistogramBins = 256;

// Native worker buffers at work+0x98 (float[256]) and work+0x498
// (int32[256]). The latter is the truncated permille view, not bin counts.
struct FrequencyHistogram256 {
    std::array<float, kFrequencyHistogramBins> normalized{};
    std::array<std::int32_t, kFrequencyHistogramBins> scaled_permille{};
};

// Resample a 64-entry normalized magnitude spectrum produced by the native
// 128-point FFT into the 256-bin frequency histogram. Returns false and clears
// output for a null pointer.
//
// The analyzed V10 engine dispatches work+4==0 and work+4!=0 to two distinct
// RVAs.  A relocation-aware instruction audit found those two bodies identical
// in this build (same constants, helper target, control flow, and arithmetic);
// only their load-relative displacements differ.  Thus this one numerical
// contract describes both observed dispatch aliases.  That static audit is
// not a claim about other engine builds or other transform lengths.
bool frequency_histogram_from_spectrum_128(
    const float* normalized_magnitude, FrequencyHistogram256& output) noexcept;

// V10 CStatFFTW real-window spectrum for the native 128-point transform.
// normalized_magnitude[0] is fixed at zero. Entries [1, 63] are the native
// magnitudes converted to float and divided by the largest non-DC magnitude.
// The native tail [64, 127] is unused vector capacity and is not exposed.
struct FrameSpectrum128 {
    std::array<float, kFrameSpectrumBins> normalized_magnitude{};
    SpectrumTension tension{};
    FrequencyHistogram256 histogram{};
};

// samples holds 128 float time-domain values from the native FFT worker.
// rotation is the circular offset (43, 50 and 59 in the captured native
// snapshots), reduced modulo 128. The native order is reconstructed: rotate,
// normalize to [0,1] in binary32, convert to double, run a forward radix-2
// FFT, take magnitudes, then generate the native float spectrum and the
// F5X/high-low ratio. This uses only standard C++; no native DLL is loaded.
// A null pointer clears the output and returns false.
bool analyze_frame_spectrum_128(const float* samples, std::ptrdiff_t rotation,
                                FrameSpectrum128& output) noexcept;

} // namespace vibra::portable
