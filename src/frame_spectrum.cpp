#include "vibra/frame_spectrum.hpp"
#include "vibra/fft_twiddles.hpp"

#include <cmath>
#include <utility>

namespace vibra::portable {
namespace {

constexpr std::size_t kN = kFrameSpectrumLength;

// Keep every binary64 operation independently rounded. In particular, an
// ARM compiler must not contract a butterfly product and sum into an FMA.
inline double add_f64(double a, double b) noexcept {
    volatile double result = a + b;
    return result;
}

inline double sub_f64(double a, double b) noexcept {
    volatile double result = a - b;
    return result;
}

inline double mul_f64(double a, double b) noexcept {
    volatile double result = a * b;
    return result;
}

inline float sub_f32(float a, float b) noexcept {
    volatile float result = a - b;
    return result;
}

inline float mul_f32(float a, float b) noexcept {
    volatile float result = a * b;
    return result;
}

inline float add_f32(float a, float b) noexcept {
    volatile float result = a + b;
    return result;
}

inline float div_f32(float a, float b) noexcept {
    volatile float result = a / b;
    return result;
}

} // namespace

bool frequency_histogram_from_spectrum_128(
    const float* normalized_magnitude, FrequencyHistogram256& output) noexcept {
    output = FrequencyHistogram256{};
    if (normalized_magnitude == nullptr) return false;

    std::uint32_t phase = 0;
    for (std::size_t i = 0; i < kFrequencyHistogramBins; ++i) {
        const float position = mul_f32(static_cast<float>(phase), 0.00390625f);
        int low = static_cast<int>(position);
        int high = low + 1;
        if (low < 256) {
            if (low == 0) low = 1;
            if (high > 255) high = 255;
            float value;
            if (i < 251 && low != high) {
                const float fraction = sub_f32(position, static_cast<float>(low));
                const float weight = sub_f32(1.0f, fraction);
                value = add_f32(mul_f32(weight, normalized_magnitude[low]),
                                mul_f32(fraction, normalized_magnitude[high]));
            } else {
                value = normalized_magnitude[low];
            }
            output.normalized[i] = value;
            output.scaled_permille[i] = static_cast<std::int32_t>(mul_f32(value, 1000.0f));
        }
        phase += 64u;
    }
    return true;
}

bool analyze_frame_spectrum_128(const float* samples, std::ptrdiff_t rotation,
                                FrameSpectrum128& output) noexcept {
    output = FrameSpectrum128{};
    if (samples == nullptr) return false;

    float minimum = samples[0];
    float maximum = samples[0];
    for (std::size_t i = 1; i < kN; ++i) {
        if (samples[i] < minimum) minimum = samples[i];
        if (samples[i] > maximum) maximum = samples[i];
    }
    if (maximum == minimum) {
        volatile float widened = maximum + 1.0f;
        maximum = widened;
    }
    const float range = sub_f32(maximum, minimum);

    const std::ptrdiff_t period = static_cast<std::ptrdiff_t>(kN);
    std::ptrdiff_t first = rotation % period;
    if (first < 0) first += period;

    std::array<double, kN> real{};
    std::array<double, kN> imag{};
    for (std::size_t i = 0; i < kN; ++i) {
        const std::size_t source = static_cast<std::size_t>(
            (first + static_cast<std::ptrdiff_t>(i)) % period);
        const float difference = sub_f32(samples[source], minimum);
        const float normalized = div_f32(difference, range);
        real[i] = static_cast<double>(normalized);
    }

    // Native radix-2 bit reversal, followed by in-place DIT butterflies.
    for (std::size_t i = 1, j = 0; i < kN; ++i) {
        std::size_t bit = kN >> 1;
        for (; (j & bit) != 0; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            std::swap(real[i], real[j]);
            std::swap(imag[i], imag[j]);
        }
    }

    const FftTwiddles128& twiddles = observed_fft_twiddles_128();
    for (std::size_t length = 2; length <= kN; length <<= 1) {
        const std::size_t half = length >> 1;
        const std::size_t stride = kN / length;
        for (std::size_t k = 0; k < half; ++k) {
            const std::size_t twiddle_index = k * stride;
            const double cosine = twiddles.cosine[twiddle_index];
            const double sine = twiddles.sine[twiddle_index];
            for (std::size_t block = k; block < kN; block += length) {
                const std::size_t other = block + half;
                const double odd_real = real[other];
                const double odd_imag = imag[other];
                const double rotated_real =
                    sub_f64(mul_f64(cosine, odd_real), mul_f64(sine, odd_imag));
                const double rotated_imag =
                    add_f64(mul_f64(sine, odd_real), mul_f64(cosine, odd_imag));
                const double even_real = real[block];
                const double even_imag = imag[block];
                real[block] = add_f64(even_real, rotated_real);
                imag[block] = add_f64(even_imag, rotated_imag);
                real[other] = sub_f64(even_real, rotated_real);
                imag[other] = sub_f64(even_imag, rotated_imag);
            }
        }
    }

    std::array<float, kFrameSpectrumBins> magnitude{};
    for (std::size_t k = 0; k < kFrameSpectrumBins; ++k) {
        const double square = add_f64(mul_f64(real[k], real[k]),
                                      mul_f64(imag[k], imag[k]));
        magnitude[k] = static_cast<float>(std::sqrt(square));
    }
    float peak = 0.0f;
    for (std::size_t k = 1; k < kFrameSpectrumBins; ++k) {
        if (magnitude[k] > peak) peak = magnitude[k];
    }
    if (peak > 0.0f) {
        for (std::size_t k = 1; k < kFrameSpectrumBins; ++k) {
            output.normalized_magnitude[k] = div_f32(magnitude[k], peak);
        }
    }
    // Native spectrum_tension takes the transform length (128) and reads its
    // first count/2 entries: exactly the 64 magnitudes stored above.
    output.tension = spectrum_tension(output.normalized_magnitude.data(), kN);
    return frequency_histogram_from_spectrum_128(output.normalized_magnitude.data(),
                                                 output.histogram);
}

} // namespace vibra::portable
