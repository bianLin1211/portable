#include "vibra/frame_spectrum.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using vibra::portable::FrameSpectrum128;
using vibra::portable::analyze_frame_spectrum_128;

namespace {

std::uint32_t to_bits(float value) {
    std::uint32_t result = 0;
    std::memcpy(&result, &value, sizeof(result));
    return result;
}

float from_bits(std::uint32_t bits) {
    float result = 0.0f;
    std::memcpy(&result, &bits, sizeof(result));
    return result;
}

std::uint32_t hex_value(const std::string& text) {
    char* end = nullptr;
    const unsigned long value = std::strtoul(text.c_str(), &end, 16);
    if (end == nullptr || *end != '\0' || value > 0xffffffffUL) {
        throw std::runtime_error("invalid hex token");
    }
    return static_cast<std::uint32_t>(value);
}

int fail(const std::string& message) {
    std::cerr << "FAIL " << message << '\n';
    return 1;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: validate_frame_spectrum native_frame_spectrum_vectors.tsv\n";
        return 2;
    }
    std::ifstream input(argv[1]);
    if (!input) return fail("cannot open vector file");

    std::string line;
    std::size_t rows = 0;
    std::size_t entries = 0;
    std::size_t exact_spectrum_entries = 0;
    std::size_t exact_f5x = 0;
    std::size_t exact_ratio = 0;
    double max_error = 0.0;
    constexpr double kSpectrumTolerance = 2.0e-6;
    while (std::getline(input, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream fields(line);
        std::string sample;
        std::size_t count = 0;
        std::ptrdiff_t rotation = 0;
        std::string f5x_hex;
        std::string ratio_hex;
        if (!(fields >> sample >> count >> rotation >> f5x_hex >> ratio_hex) ||
            count != vibra::portable::kFrameSpectrumLength) {
            return fail("bad row metadata: " + sample);
        }
        std::array<float, vibra::portable::kFrameSpectrumLength> raw{};
        std::array<float, vibra::portable::kFrameSpectrumBins> expected{};
        std::string token;
        for (float& value : raw) {
            if (!(fields >> token)) return fail("missing raw sample: " + sample);
            value = from_bits(hex_value(token));
        }
        for (float& value : expected) {
            if (!(fields >> token)) return fail("missing spectrum entry: " + sample);
            value = from_bits(hex_value(token));
        }
        if (fields >> token) return fail("unexpected trailing field: " + sample);

        FrameSpectrum128 got;
        if (!analyze_frame_spectrum_128(raw.data(), rotation, got)) {
            return fail("analyze returned false: " + sample);
        }
        if (got.normalized_magnitude[0] != 0.0f) {
            return fail("DC output was not cleared: " + sample);
        }
        double row_max_error = 0.0;
        for (std::size_t k = 0; k < expected.size(); ++k) {
            const double error = std::fabs(double(got.normalized_magnitude[k]) -
                                           double(expected[k]));
            if (error > row_max_error) row_max_error = error;
            if (error > kSpectrumTolerance) {
                std::ostringstream message;
                message << sample << " bin=" << k << " got="
                        << std::setprecision(10) << got.normalized_magnitude[k]
                        << " expected=" << expected[k] << " error=" << error;
                return fail(message.str());
            }
            if (to_bits(got.normalized_magnitude[k]) == to_bits(expected[k])) {
                ++exact_spectrum_entries;
            }
            ++entries;
        }
        if (row_max_error > max_error) max_error = row_max_error;
        const float native_f5x = from_bits(hex_value(f5x_hex));
        const float native_ratio = from_bits(hex_value(ratio_hex));
        if (to_bits(got.tension.f5x) == to_bits(native_f5x)) ++exact_f5x;
        if (to_bits(got.tension.high_to_low_ratio) == to_bits(native_ratio)) ++exact_ratio;
        if (std::fabs(got.tension.f5x - native_f5x) > 1.0e-6f ||
            std::fabs(got.tension.high_to_low_ratio - native_ratio) > 1.0e-6f) {
            std::ostringstream message;
            message << sample << " tension got=" << std::setprecision(10)
                    << got.tension.f5x << "/" << got.tension.high_to_low_ratio
                    << " expected=" << native_f5x << "/" << native_ratio;
            return fail(message.str());
        }
        std::cout << "PASS frame_spectrum " << sample << " rotation=" << rotation
                  << " f5x=" << std::setprecision(9) << got.tension.f5x << " ["
                  << std::hex << to_bits(got.tension.f5x) << std::dec << "] ratio="
                  << got.tension.high_to_low_ratio << " spectrum_max_abs_error="
                  << std::setprecision(3) << std::scientific << row_max_error
                  << std::defaultfloat << '\n';
        ++rows;
    }
    if (rows != 4) return fail("expected four native snapshots");

    FrameSpectrum128 output;
    output.normalized_magnitude.fill(1.0f);
    output.tension.f5x = 1.0f;
    output.tension.high_to_low_ratio = 1.0f;
    if (analyze_frame_spectrum_128(nullptr, 0, output)) return fail("null pointer accepted");
    for (float value : output.normalized_magnitude) {
        if (value != 0.0f) return fail("null pointer did not clear output");
    }
    if (output.tension.f5x != 0.0f || output.tension.high_to_low_ratio != 0.0f) {
        return fail("null pointer did not clear tension");
    }

    std::array<float, vibra::portable::kFrameSpectrumLength> constant{};
    constant.fill(2.5f);
    if (!analyze_frame_spectrum_128(constant.data(), 59, output)) {
        return fail("constant input rejected");
    }
    for (float value : output.normalized_magnitude) {
        if (value != 0.0f) return fail("constant input produced a nonzero spectrum");
    }
    if (output.tension.f5x != 0.0f || output.tension.high_to_low_ratio != 0.0f) {
        return fail("constant input produced nonzero tension");
    }

    std::array<float, vibra::portable::kFrameSpectrumLength> impulse{};
    impulse[0] = 1.0f;
    FrameSpectrum128 zero_rotation;
    FrameSpectrum128 positive_rotation;
    FrameSpectrum128 negative_rotation;
    if (!analyze_frame_spectrum_128(impulse.data(), 0, zero_rotation) ||
        !analyze_frame_spectrum_128(impulse.data(), 37, positive_rotation)) {
        return fail("impulse rejected");
    }
    impulse[37] = 1.0f;
    impulse[0] = 0.0f;
    if (!analyze_frame_spectrum_128(impulse.data(), -91, negative_rotation)) {
        return fail("negative rotation rejected");
    }
    for (std::size_t k = 1; k < zero_rotation.normalized_magnitude.size(); ++k) {
        if (std::fabs(zero_rotation.normalized_magnitude[k] - 1.0f) > 2.0e-6f) {
            return fail("unit impulse spectrum is not flat");
        }
        if (to_bits(positive_rotation.normalized_magnitude[k]) !=
                to_bits(negative_rotation.normalized_magnitude[k]) ||
            to_bits(positive_rotation.normalized_magnitude[k]) !=
                to_bits(zero_rotation.normalized_magnitude[k])) {
            return fail("circular rotation changed impulse spectrum bits");
        }
    }
    if (zero_rotation.tension.f5x != 0.5f ||
        zero_rotation.tension.high_to_low_ratio != 1.0f) {
        return fail("flat impulse tension mismatch");
    }

    std::cout << "PASS summary: native_traces=" << rows
              << " spectrum_entries=" << entries
              << " exact_spectrum_entries=" << exact_spectrum_entries
              << " max_abs_error=" << std::setprecision(12) << std::scientific << max_error
              << " tolerance=" << kSpectrumTolerance << std::defaultfloat
              << " exact_f5x=" << exact_f5x << "/" << rows
              << " exact_ratio=" << exact_ratio << "/" << rows
              << " null_constant_impulse_rotation=true\n";
    return 0;
}
