#include "vibra/spectrum.hpp"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

float from_bits(std::uint32_t bits) {
    float value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

std::uint32_t to_bits(float value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

std::uint32_t parse_hex(const std::string& text) {
    std::uint32_t value = 0;
    std::istringstream in(text);
    in >> std::hex >> value;
    if (!in || !in.eof()) throw std::runtime_error("invalid hexadecimal word");
    return value;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: validate_spectrum native_fft_ratio_vectors.tsv\n";
        return 64;
    }
    std::ifstream input(argv[1]);
    if (!input) return 65;
    std::string line;
    if (!std::getline(input, line)) return 66;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const std::string header =
        "sample\tn\texpected_f5x_bits\texpected_ratio_bits\tspectrum_f32_bits";
    if (line != header) return 67;

    constexpr double tolerance = 1.0e-6;
    double max_f5x_error = 0.0;
    double max_ratio_error = 0.0;
    int checked = 0;
    int exact_f5x = 0;
    int exact_ratio = 0;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        std::istringstream row(line);
        std::string sample, f5x_text, ratio_text, cell;
        std::size_t count = 0;
        if (!std::getline(row, sample, '\t') ||
            !(row >> count) || count == 0 || count > 65536 ||
            !(row >> f5x_text >> ratio_text)) {
            std::cerr << "FAIL malformed TSV row\n";
            return 68;
        }
        std::vector<float> spectrum;
        spectrum.reserve(count);
        while (row >> cell) spectrum.push_back(from_bits(parse_hex(cell)));
        if (spectrum.size() != count) {
            std::cerr << "FAIL spectrum count\n";
            return 69;
        }
        const float expected_f5x = from_bits(parse_hex(f5x_text));
        const float expected_ratio = from_bits(parse_hex(ratio_text));
        const auto got = vibra::portable::spectrum_tension(spectrum.data(), spectrum.size());
        const double error_f5x = std::abs(double(got.f5x) - double(expected_f5x));
        const double error_ratio = std::abs(double(got.high_to_low_ratio) - double(expected_ratio));
        max_f5x_error = std::max(max_f5x_error, error_f5x);
        max_ratio_error = std::max(max_ratio_error, error_ratio);
        if (error_f5x > tolerance || error_ratio > tolerance) {
            std::cerr << "FAIL " << sample << " f5x=" << got.f5x
                      << " expected=" << expected_f5x << " error=" << error_f5x
                      << " ratio_error=" << error_ratio << "\n";
            return 70;
        }
        if (to_bits(got.f5x) == to_bits(expected_f5x)) ++exact_f5x;
        if (to_bits(got.high_to_low_ratio) == to_bits(expected_ratio)) ++exact_ratio;
        ++checked;
        std::cout << "PASS " << sample << " count=" << count
                  << " f5x=" << std::setprecision(9) << got.f5x
                  << " ratio=" << got.high_to_low_ratio
                  << " f5x_bits=" << std::hex << std::setw(8) << std::setfill('0')
                  << to_bits(got.f5x) << std::dec << "\n";
    }
    if (checked == 0) return 71;

    const auto none = vibra::portable::spectrum_tension(nullptr, 128);
    const float tiny[] = {0.0f, 2.0f, 4.0f, 6.0f, 8.0f, 10.0f, 12.0f, 14.0f};
    const auto small = vibra::portable::spectrum_tension(tiny, 8);
    const auto zero = vibra::portable::spectrum_tension(tiny, 1);
    if (none.f5x != 0.0f || none.high_to_low_ratio != 0.0f ||
        zero.f5x != 0.0f || zero.high_to_low_ratio != 0.0f ||
        std::abs(small.f5x - (5.0f / (2.0f + 5.0f))) > 1.0e-6f ||
        std::abs(small.high_to_low_ratio - 2.5f) > 1.0e-6f) {
        std::cerr << "FAIL boundary cases\n";
        return 72;
    }
    std::cout << "PASS spectrum_tension vectors=" << checked
              << " exact_f5x=" << exact_f5x << " exact_ratio=" << exact_ratio
              << " max_abs_f5x_error=" << std::setprecision(3) << max_f5x_error
              << " max_abs_ratio_error=" << max_ratio_error
              << " tolerance=" << tolerance << " boundary=true\n";
    return 0;
}
