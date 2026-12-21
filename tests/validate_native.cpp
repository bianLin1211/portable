#include "vibra/histogram.hpp"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

namespace {

bool parse_int(const std::string& text, std::int32_t& out) {
    try {
        std::size_t used = 0;
        long value = std::stol(text, &used, 10);
        if (used != text.size() || value < INT32_MIN || value > INT32_MAX) return false;
        out = static_cast<std::int32_t>(value);
        return true;
    } catch (...) {
        return false;
    }
}

float bits_to_float(std::uint32_t bits) {
    float result;
    static_assert(sizeof(result) == sizeof(bits), "float must be 32-bit");
    std::memcpy(&result, &bits, sizeof(result));
    return result;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: validate_native <native_hist_vectors.tsv>\n";
        return 64;
    }
    std::ifstream input(argv[1]);
    if (!input) {
        std::cerr << "cannot open vectors: " << argv[1] << "\n";
        return 66;
    }
    std::string line;
    if (!std::getline(input, line)) return 65;

    constexpr double kNativeIntegerResolution = 1.0 / 1000.0;
    constexpr double kFloatAllowance = 1e-6;
    constexpr double kTolerance = kNativeIntegerResolution + kFloatAllowance;

    std::size_t vectors = 0;
    std::size_t bins = 0;
    std::size_t forward_exact = 0;
    double worst_error = 0.0;
    std::size_t worst_id = 0;
    while (std::getline(input, line)) {
        if (line.empty()) continue;
        std::istringstream row(line);
        std::string cell;
        std::int32_t id = 0;
        if (!std::getline(row, cell, '\t') || !parse_int(cell, id)) {
            std::cerr << "bad id in vector " << vectors << "\n";
            return 65;
        }
        vibra::portable::Histogram256 raw{};
        for (auto& value : raw) {
            if (!std::getline(row, cell, '\t') || !parse_int(cell, value)) {
                std::cerr << "bad integer bin in vector " << id << "\n";
                return 65;
            }
        }
        vibra::portable::NormalizedHistogram256 expected{};
        for (float& value : expected) {
            if (!std::getline(row, cell, '\t')) {
                std::cerr << "missing expected bin in vector " << id << "\n";
                return 65;
            }
            std::size_t used = 0;
            unsigned long bits = 0;
            try {
                bits = std::stoul(cell, &used, 16);
            } catch (...) {
                return 65;
            }
            if (used != cell.size() || bits > 0xffffffffUL) return 65;
            value = bits_to_float(static_cast<std::uint32_t>(bits));
        }
        if (std::getline(row, cell, '\t')) {
            std::cerr << "extra column in vector " << id << "\n";
            return 65;
        }

        const auto actual = vibra::portable::normalize_histogram(raw);
        vibra::portable::Histogram256 requantized{};
        if (!vibra::portable::quantize_histogram_permille(expected, requantized)) {
            std::cerr << "FAIL forward quantization rejected native view id=" << id << "\n";
            return 1;
        }
        for (std::size_t i = 0; i < actual.size(); ++i) {
            if (requantized[i] != raw[i]) {
                std::cerr << "FAIL forward id=" << id << " bin=" << i
                          << " expected=" << raw[i] << " actual=" << requantized[i] << "\n";
                return 1;
            }
            ++forward_exact;
            double error = std::fabs(static_cast<double>(actual[i]) - expected[i]);
            if (!std::isfinite(error) || error > kTolerance) {
                std::cerr << "FAIL id=" << id << " bin=" << i
                          << " error=" << std::setprecision(12) << error << "\n";
                return 1;
            }
            if (error > worst_error) {
                worst_error = error;
                worst_id = static_cast<std::size_t>(id);
            }
            ++bins;
        }
        ++vectors;
    }
    if (vectors == 0) return 65;

    vibra::portable::Histogram256 empty{};
    empty.fill(-4);
    for (float value : vibra::portable::normalize_histogram(empty)) {
        if (value != 0.0f) {
            std::cerr << "FAIL zero/nonpositive input\n";
            return 1;
        }
    }

    vibra::portable::NormalizedHistogram256 normalized{};
    vibra::portable::Histogram256 scaled{};
    scaled.fill(123);
    if (!vibra::portable::quantize_histogram_permille(normalized, scaled) ||
        scaled != vibra::portable::Histogram256{}) {
        std::cerr << "FAIL zero histogram forward quantization\n";
        return 1;
    }
    normalized[0] = 1.0f;
    normalized[1] = 0.0f;
    if (!vibra::portable::quantize_histogram_permille(normalized, scaled) ||
        scaled[0] != 1000 || scaled[1] != 0) {
        std::cerr << "FAIL valid forward quantization\n";
        return 1;
    }
    const float invalid_values[] = {
        -0.0001f, 1.0000001f, std::numeric_limits<float>::infinity(),
        -std::numeric_limits<float>::infinity(),
        std::numeric_limits<float>::quiet_NaN()};
    for (float bad : invalid_values) {
        normalized[0] = bad;
        normalized[1] = 0.5f;
        scaled.fill(123);
        if (vibra::portable::quantize_histogram_permille(normalized, scaled)) {
            std::cerr << "FAIL invalid forward quantization accepted\n";
            return 1;
        }
        for (std::int32_t value : scaled) {
            if (value != 0) {
                std::cerr << "FAIL invalid forward quantization did not clear\n";
                return 1;
            }
        }
    }

    std::cout << "PASS vectors=" << vectors << " bins=" << bins
              << " forward_int32_exact=" << forward_exact << "/" << bins
              << " max_abs_error=" << std::setprecision(12) << worst_error
              << " worst_id=" << worst_id << " lossy_view_bound=" << kTolerance
              << " invalid_contracts=5/5\n";
    return 0;
}
