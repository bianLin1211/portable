#include "vibra/aura.hpp"
#include "vibra/histogram.hpp"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

using vibra::portable::AuraLine;
using vibra::portable::Histogram256;

static int fail(const std::string& message) {
    std::cerr << "FAIL " << message << "\n";
    return 1;
}

static bool parse_int32(const std::string& text, std::int32_t& value) {
    if (text.empty()) return false;
    std::size_t parsed = 0;
    try {
        const long long number = std::stoll(text, &parsed);
        if (parsed != text.size() || number < std::numeric_limits<std::int32_t>::min() ||
            number > std::numeric_limits<std::int32_t>::max()) return false;
        value = static_cast<std::int32_t>(number);
        return true;
    } catch (...) {
        return false;
    }
}

int main(int argc, char** argv) {
    if (argc != 2) return fail("usage: validate_width_histogram native_aura_hist_vectors.tsv");
    std::ifstream input(argv[1], std::ios::binary);
    if (!input) return fail("cannot open vectors");

    int views = 0;
    int exact_bins = 0;
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#' || line.rfind("capture\t", 0) == 0) continue;
        std::vector<std::string> columns;
        std::size_t start = 0;
        for (;;) {
            const auto end = line.find('\t', start);
            columns.push_back(line.substr(start, end == std::string::npos ? end : end - start));
            if (end == std::string::npos) break;
            start = end + 1;
        }
        if (columns.size() != 7) return fail("bad column count");

        std::int32_t nproc = -1, modeB = -1, nonzero = -1, sum = -1;
        if (!parse_int32(columns[1], nproc) || !parse_int32(columns[2], modeB) ||
            !parse_int32(columns[3], nonzero) || !parse_int32(columns[4], sum) ||
            nproc != (views % 6) / 2 || modeB != views % 2) return fail("bad view metadata");

        Histogram256 expected{};
        std::size_t parsed_bins = 0;
        int actual_nonzero = 0;
        long long actual_sum = 0;
        std::istringstream bins(columns[5]);
        std::string token;
        while (std::getline(bins, token, ',')) {
            if (parsed_bins >= expected.size()) return fail("too many raw bins");
            std::int32_t value = 0;
            if (!parse_int32(token, value) || value < 0) return fail("bad raw bin");
            expected[parsed_bins] = value;
            actual_nonzero += value != 0;
            actual_sum += value;
            ++parsed_bins;
        }
        if (parsed_bins != expected.size() || actual_nonzero != nonzero ||
            actual_sum != sum) return fail("bad raw metadata");

        std::vector<AuraLine> rows;
        std::size_t row_start = 0;
        while (row_start < columns[6].size()) {
            const auto row_end = columns[6].find(';', row_start);
            const std::string row_text = columns[6].substr(
                row_start, row_end == std::string::npos ? row_end : row_end - row_start);
            std::vector<std::string> fields;
            std::size_t field_start = 0;
            for (;;) {
                const auto field_end = row_text.find(',', field_start);
                fields.push_back(row_text.substr(field_start, field_end == std::string::npos
                                                                 ? field_end : field_end - field_start));
                if (field_end == std::string::npos) break;
                field_start = field_end + 1;
            }
            if (fields.size() != 4) return fail("bad Aura row");
            AuraLine row{};
            if (!parse_int32(fields[0], row.width_left) || !parse_int32(fields[1], row.width_right) ||
                !parse_int32(fields[2], row.color_left) || !parse_int32(fields[3], row.color_right)) {
                return fail("bad Aura value");
            }
            rows.push_back(row);
            if (row_end == std::string::npos) break;
            row_start = row_end + 1;
        }

        Histogram256 actual{};
        actual.fill(-1);
        if (!vibra::portable::width_histogram(rows.data(), rows.size(), actual)) {
            return fail(columns[0] + ": width_histogram rejected native rows");
        }
        for (std::size_t i = 0; i < actual.size(); ++i) {
            if (actual[i] != expected[i]) {
                std::cerr << columns[0] << ": bin " << i << " actual " << actual[i]
                          << " expected " << expected[i] << "\n";
                return fail("raw statHistW mismatch");
            }
        }
        std::cout << columns[0] << ": " << rows.size() << " rows -> 256 exact raw bins\n";
        exact_bins += 256;
        ++views;
    }
    if (views != 12) return fail("expected 12 native Aura -> histogram vectors");

    Histogram256 output{};
    output.fill(7);
    if (!vibra::portable::width_histogram(nullptr, 0, output) || output[0] != 0) {
        return fail("null/empty contract");
    }
    output.fill(7);
    if (vibra::portable::width_histogram(nullptr, 1, output) || output[0] != 0) {
        return fail("null rows accepted");
    }
    const AuraLine valid{10, 0, 3, 255};
    if (!vibra::portable::width_histogram(&valid, 1, output) || output[3] != 10 ||
        output[255] != 0) return fail("one-sided row");
    const AuraLine bad_color{10, 0, 256, 0};
    if (vibra::portable::width_histogram(&bad_color, 1, output) || output[3] != 0) {
        return fail("out-of-range positive-width color accepted");
    }
    const AuraLine zero_width_bad_color{0, 0, -1, 999};
    if (!vibra::portable::width_histogram(&zero_width_bad_color, 1, output) ||
        output[0] != 0) return fail("zero-width colors must be ignored");
    const AuraLine negative_width{-10, 0, 3, 0};
    if (vibra::portable::width_histogram(&negative_width, 1, output) || output[0] != 0) {
        return fail("negative width accepted");
    }
    const AuraLine overflow{std::numeric_limits<std::int32_t>::max(), 1, 100, 100};
    if (vibra::portable::width_histogram(&overflow, 1, output) || output[0] != 0) {
        return fail("int32 overflow accepted");
    }

    std::cout << "PASS width_histogram: views=" << views << " exact_raw_bins=" << exact_bins
              << " two_independent_native_sessions\n";
    return 0;
}
