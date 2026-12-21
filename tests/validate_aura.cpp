#include "vibra/aura.hpp"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using vibra::portable::AuraLine;

static std::vector<std::string> split(const std::string& text, char separator) {
    std::vector<std::string> result;
    std::size_t start = 0;
    for (;;) {
        const std::size_t end = text.find(separator, start);
        result.push_back(text.substr(start, end == std::string::npos ? end : end - start));
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return result;
}

static int fail(const std::string& message) {
    std::cerr << "FAIL " << message << "\n";
    return 1;
}

int main(int argc, char** argv) {
    if (argc != 2) return fail("usage: validate_aura native_aura_vectors.tsv");
    std::ifstream input(argv[1], std::ios::binary);
    if (!input) return fail("cannot open vectors");

    bool haveComfort = false;
    float nativeP16 = 0.0f, nativeP17 = 0.0f, nativeP18 = 0.0f;
    std::string line;
    int views = 0, stressComparisons = 0, symmetryComparisons = 0;
    double maxStressError = 0.0, maxSymmetryError = 0.0;
    constexpr double kStressTolerance = 1e-6;
    constexpr double kSymmetryTolerance = 1e-6;

    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        if (line.rfind("# native_comfort ", 0) == 0) {
            std::istringstream meta(line.substr(std::string("# native_comfort ").size()));
            std::string key16, key17, key18;
            if (meta >> key16 >> key17 >> key18 && key16.rfind("p16=", 0) == 0 &&
                key17.rfind("p17=", 0) == 0 && key18.rfind("p18=", 0) == 0) {
                std::istringstream values(key16.substr(4) + " " + key17.substr(4) + " " +
                                          key18.substr(4));
                values >> nativeP16 >> nativeP17 >> nativeP18;
                if (!values.fail()) haveComfort = true;
            }
            continue;
        }
        if (line[0] == '#') continue;
        const auto columns = split(line, '\t');
        if (columns.size() != 5) return fail("bad column count");
        const auto rowTexts = split(columns[4], ';');
        std::vector<AuraLine> rows;
        rows.reserve(rowTexts.size());
        for (const auto& text : rowTexts) {
            const auto numbers = split(text, ',');
            if (numbers.size() != 4) return fail("bad row");
            AuraLine row{};
            row.width_left = static_cast<std::int32_t>(std::stoll(numbers[0]));
            row.width_right = static_cast<std::int32_t>(std::stoll(numbers[1]));
            row.color_left = static_cast<std::int32_t>(std::stoll(numbers[2]));
            row.color_right = static_cast<std::int32_t>(std::stoll(numbers[3]));
            rows.push_back(row);
        }
        ++views;
        const float actualStress = vibra::portable::stress(rows.data(), rows.size());
        const float actualSymmetry = vibra::portable::comfort_symmetry(rows.data(), rows.size());
        if (!std::isfinite(actualStress) || actualStress < 0.0f || actualStress > 1.0f) {
            return fail("stress outside [0,1]");
        }
        if (!columns[2].empty()) {
            const float expected = std::stof(columns[2]);
            const double error = std::fabs(double(actualStress) - double(expected));
            if (!(error <= kStressTolerance)) return fail("native stress mismatch");
            maxStressError = error > maxStressError ? error : maxStressError;
            ++stressComparisons;
        }
        if (!columns[3].empty()) {
            const float expected = std::stof(columns[3]);
            const double error = std::fabs(double(actualSymmetry) - double(expected));
            if (!(error <= kSymmetryTolerance)) return fail("native symmetry mismatch");
            maxSymmetryError = error > maxSymmetryError ? error : maxSymmetryError;
            ++symmetryComparisons;
        }
    }

    if (views != 6 || stressComparisons != 2 || symmetryComparisons != 1 || !haveComfort) {
        return fail("unexpected native vector coverage");
    }
    const double comfortError = std::fabs(double(vibra::portable::average_comfort(nativeP16, nativeP17)) -
                                          double(nativeP18));
    if (!(comfortError <= 1e-6)) return fail("native average comfort mismatch");

    // Pure boundary checks supplement, rather than replace, native vectors.
    if (vibra::portable::stress(nullptr, 0) != 0.0f ||
        vibra::portable::comfort_symmetry(nullptr, 0) != 0.0f) {
        return fail("empty inputs must return zero");
    }
    const AuraLine skipped{-1, 100, 255, 1};
    if (vibra::portable::stress(&skipped, 1) != 0.0f) return fail("invalid stress row accepted");
    const AuraLine ignored{0, 0, 200, 0};
    if (vibra::portable::comfort_symmetry(&ignored, 1) != 0.0f) return fail("zero-width row accepted");
    const AuraLine oneSided{100, 0, 100, 100};
    if (vibra::portable::comfort_symmetry(&oneSided, 1) != 0.0f) return fail("one-sided row");
    const AuraLine equal{100, 100, 80, 80};
    if (vibra::portable::comfort_symmetry(&equal, 1) != 1.0f) return fail("matching row");
    const AuraLine colorOnly{100, 100, 0, 255};
    if (vibra::portable::comfort_symmetry(&colorOnly, 1) != 0.5f) return fail("color-only row");
    const AuraLine mixed{100, 50, 200, 100};
    if (vibra::portable::stress(&mixed, 1) != 0.5f) return fail("stress relative disparity");
    if (vibra::portable::average_comfort(0.2f, 0.4f) != 0.3f) return fail("comfort average");

    std::cout << "PASS aura_views=" << views << " stress_native=" << stressComparisons
              << " symmetry_native=" << symmetryComparisons << " comfort_native=1"
              << " max_stress_abs_error=" << maxStressError
              << " max_symmetry_abs_error=" << maxSymmetryError
              << " comfort_abs_error=" << comfortError
              << " stress_tolerance=" << kStressTolerance
              << " symmetry_tolerance=" << kSymmetryTolerance << "\n";
    return 0;
}
