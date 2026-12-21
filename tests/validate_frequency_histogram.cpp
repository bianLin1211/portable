#include "vibra/frame_spectrum.hpp"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

using vibra::portable::FrameSpectrum128;
using vibra::portable::FrequencyHistogram256;
using vibra::portable::analyze_frame_spectrum_128;
using vibra::portable::frequency_histogram_from_spectrum_128;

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
        std::cerr << "usage: validate_frequency_histogram native_frequency_histogram_vectors.tsv\n";
        return 2;
    }
    std::ifstream input(argv[1]);
    if (!input) return fail("cannot open vector file");
    std::string line;
    std::size_t rows = 0;
    std::size_t float_entries = 0;
    std::size_t int_entries = 0;
    std::size_t exact_float = 0;
    std::size_t exact_int = 0;
    while (std::getline(input, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream fields(line);
        std::string sample;
        std::ptrdiff_t rotation = 0;
        if (!(fields >> sample >> rotation)) return fail("bad row metadata");
        std::array<float, vibra::portable::kFrameSpectrumLength> raw{};
        std::string token;
        for (float& value : raw) {
            if (!(fields >> token)) return fail("missing raw: " + sample);
            value = from_bits(hex_value(token));
        }
        FrequencyHistogram256 expected;
        for (std::size_t i = 0; i < expected.normalized.size(); ++i) {
            std::string text;
            if (!(fields >> text)) return fail("missing float histogram: " + sample);
            const float value = from_bits(hex_value(text));
            expected.normalized[i] = value;
            expected.scaled_permille[i] = static_cast<std::int32_t>(value * 1000.0f);
        }
        for (std::int32_t& value : expected.scaled_permille) {
            if (!(fields >> value)) return fail("missing integer histogram: " + sample);
        }
        if (fields >> token) return fail("unexpected trailing field: " + sample);
        FrameSpectrum128 got;
        if (!analyze_frame_spectrum_128(raw.data(), rotation, got)) {
            return fail("analysis failed: " + sample);
        }
        for (std::size_t i = 0; i < expected.normalized.size(); ++i) {
            if (to_bits(got.histogram.normalized[i]) == to_bits(expected.normalized[i])) {
                ++exact_float;
            } else {
                return fail(sample + " normalized histogram bin=" + std::to_string(i));
            }
            if (got.histogram.scaled_permille[i] == expected.scaled_permille[i]) {
                ++exact_int;
            } else {
                return fail(sample + " scaled histogram bin=" + std::to_string(i));
            }
            ++float_entries;
            ++int_entries;
        }
        std::cout << "PASS frequency_histogram " << sample
                  << " float_bins=256 exact int_bins=256 exact\n";
        ++rows;
    }
    if (rows != 4) return fail("expected four native traces");

    FrequencyHistogram256 result;
    result.normalized.fill(1.0f);
    result.scaled_permille.fill(1);
    if (frequency_histogram_from_spectrum_128(nullptr, result) ||
        result.normalized[0] != 0.0f || result.scaled_permille[0] != 0) {
        return fail("null input contract");
    }
    std::array<float, vibra::portable::kFrameSpectrumBins> spectrum{};
    spectrum.fill(1.0f);
    spectrum[0] = 0.0f;
    if (!frequency_histogram_from_spectrum_128(spectrum.data(), result)) {
        return fail("flat spectrum rejected");
    }
    for (std::size_t i = 0; i < result.normalized.size(); ++i) {
        if (result.normalized[i] != 1.0f || result.scaled_permille[i] != 1000) {
            return fail("flat spectrum histogram mismatch");
        }
    }
    for (std::size_t i = 0; i < spectrum.size(); ++i) spectrum[i] = static_cast<float>(i);
    if (!frequency_histogram_from_spectrum_128(spectrum.data(), result)) {
        return fail("ramp spectrum rejected");
    }
    if (result.normalized[0] != 1.0f || result.normalized[4] != 1.0f ||
        result.normalized[5] != 1.25f || result.normalized[250] != 62.5f ||
        result.normalized[251] != 62.0f || result.normalized[252] != 63.0f ||
        result.normalized[255] != 63.0f) {
        return fail("endpoint/interpolation boundary mismatch");
    }
    if (result.scaled_permille[5] != 1250 || result.scaled_permille[250] != 62500 ||
        result.scaled_permille[251] != 62000 || result.scaled_permille[255] != 63000) {
        return fail("permille truncation mismatch");
    }
    spectrum.fill(0.0f);
    if (!frequency_histogram_from_spectrum_128(spectrum.data(), result)) {
        return fail("zero spectrum rejected");
    }
    for (std::size_t i = 0; i < result.normalized.size(); ++i) {
        if (result.normalized[i] != 0.0f || result.scaled_permille[i] != 0) {
            return fail("zero spectrum did not clear output");
        }
    }
    std::cout << "PASS summary: native_traces=" << rows
              << " float_entries=" << float_entries << " exact_float=" << exact_float
              << " int_entries=" << int_entries << " exact_int=" << exact_int
              << " synthetic_branch_edges=true\n";
    return 0;
}
