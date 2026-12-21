#include "vibra/derived.hpp"

#include <climits>
#include <cmath>
#include <cstddef>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace {

bool parse_uint(const std::string& text, int& value) {
    if (text.empty() || (text.size() > 1 && text[0] == '0')) return false;
    int result = 0;
    for (char ch : text) {
        if (ch < '0' || ch > '9') return false;
        if (result > (std::numeric_limits<int>::max() - (ch - '0')) / 10) return false;
        result = result * 10 + (ch - '0');
    }
    value = result;
    return true;
}

std::vector<std::string> split_tabs(const std::string& line) {
    std::vector<std::string> cells;
    std::size_t begin = 0;
    while (true) {
        const std::size_t end = line.find('\t', begin);
        cells.push_back(line.substr(begin, end == std::string::npos
                                          ? std::string::npos : end - begin));
        if (end == std::string::npos) break;
        begin = end + 1;
    }
    return cells;
}

}  // namespace

int main(int argc, char** argv) {
    namespace d = vibra::portable::derived;
    if (argc != 2) {
        std::cerr << "usage: validate_psych_factor_thresholds "
                     "<native_psych_factor_thresholds.tsv>\n";
        return 64;
    }
    std::ifstream input(argv[1], std::ios::binary);
    if (!input) {
        std::cerr << "cannot open psych factor thresholds: " << argv[1] << "\n";
        return 66;
    }
    std::string line;
    if (!std::getline(input, line) ||
        line != "factor_index\trange_min\trange_max\tobservations" ||
        (!line.empty() && line.back() == '\r')) {
        std::cerr << "FAIL psych factor range vector header\n";
        return 1;
    }
    std::size_t checks = 0;
    if (d::psych_factor_range_entry_count != 12) {
        std::cerr << "FAIL psych factor range entry count\n";
        return 1;
    }
    ++checks;
    const int expected_min[d::psych_factor_range_entry_count] = {
        20, 20, 15, 20, 40, 50, 20, 50, 15, 10, 20, 30};
    const int expected_max[d::psych_factor_range_entry_count] = {
        50, 40, 40, 50, 80, 80, 40, 80, 25, 50, 50, 60};
    for (int index = 0; index < static_cast<int>(d::psych_factor_range_entry_count);
         ++index) {
        const d::PsychFactorRangeEntry* entry = d::psych_factor_range_entry(index);
        if (entry == nullptr || d::psych_factor_range_entry(index) != entry ||
            entry->factor_index != index ||
            entry->range_min != expected_min[index] ||
            entry->range_max != expected_max[index]) {
            std::cerr << "FAIL psych factor static range entry " << index << "\n";
            return 1;
        }
        // Non-null entry, stable address, index, lower bound, upper bound.
        checks += 5;
        const double low = static_cast<double>(expected_min[index]);
        const double high = static_cast<double>(expected_max[index]);
        const d::PsychFactorState probes[] = {
            d::psych_factor_state(low - 0.5, low, high),
            d::psych_factor_state(low - 1.0e-9, low, high),
            d::psych_factor_state(low, low, high),
            d::psych_factor_state(low + 0.25, low, high),
            d::psych_factor_state((low + high) * 0.5, low, high),
            d::psych_factor_state(high, low, high),
            d::psych_factor_state(high + 1.0e-9, low, high),
            d::psych_factor_state(high + 0.5, low, high),
        };
        const d::PsychFactorState expected_states[] = {
            d::PsychFactorState::Low, d::PsychFactorState::Low,
            d::PsychFactorState::Normal, d::PsychFactorState::Normal,
            d::PsychFactorState::Normal, d::PsychFactorState::Normal,
            d::PsychFactorState::High, d::PsychFactorState::High,
        };
        for (std::size_t probe = 0; probe < 8; ++probe) {
            if (probes[probe] != expected_states[probe]) {
                std::cerr << "FAIL psych factor state boundary factor " << index
                          << " probe " << probe << "\n";
                return 1;
            }
            ++checks;
        }
    }
    const int outside[] = {-1, -12, 12, 13, INT_MIN, INT_MAX};
    for (int index : outside) {
        if (d::psych_factor_range_entry(index) != nullptr) {
            std::cerr << "FAIL psych factor outside range index " << index << "\n";
            return 1;
        }
        ++checks;
    }
    std::size_t rows = 0;
    std::size_t observations = 0;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') {
            std::cerr << "FAIL psych factor CRLF row " << rows << "\n";
            return 1;
        }
        if (line.empty()) continue;
        const auto cells = split_tabs(line);
        if (cells.size() != 4 || rows >= d::psych_factor_range_entry_count) {
            std::cerr << "FAIL psych factor range row width/count " << rows << "\n";
            return 1;
        }
        int index = 0, lower = 0, upper = 0, seen = 0;
        if (!parse_uint(cells[0], index) || !parse_uint(cells[1], lower) ||
            !parse_uint(cells[2], upper) || !parse_uint(cells[3], seen)) {
            std::cerr << "FAIL psych factor range integer row " << rows << "\n";
            return 1;
        }
        const d::PsychFactorRangeEntry* entry =
            d::psych_factor_range_entry(static_cast<int>(rows));
        if (entry == nullptr || index != static_cast<int>(rows) ||
            lower != entry->range_min || upper != entry->range_max ||
            lower != expected_min[rows] || upper != expected_max[rows] ||
            seen != 1896) {
            std::cerr << "FAIL psych factor range row " << rows
                      << " index=" << index << " range=" << lower << ".." << upper
                      << " observations=" << seen << "\n";
            return 1;
        }
        checks += 8;
        observations += static_cast<std::size_t>(seen);
        ++rows;
    }
    if (rows != 12 || observations != 22752) {
        std::cerr << "FAIL psych factor range history counts rows=" << rows
                  << " observations=" << observations << "\n";
        return 1;
    }
    std::cout << "PASS psych_factor_range_vectors=" << rows
              << " checks=" << checks << " range_rows=" << rows
              << " range_observations=" << observations << "\n";
    return 0;
}
