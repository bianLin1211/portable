#include "vibra/period_stats.hpp"

#include <cfloat>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

using vibra::portable::PeriodStatBank100;

namespace {

struct TraceCall {
    std::uint32_t input_bits = 0;
    std::uint32_t return_bits = 0;
    unsigned slot = 0;
};

struct ChangeRuns {
    std::vector<std::uint32_t> f6;
    std::vector<std::uint32_t> f7;
    std::vector<std::uint32_t> f8;
    std::vector<std::uint32_t> f9;
};

std::uint32_t bits(float value) {
    std::uint32_t raw = 0;
    std::memcpy(&raw, &value, sizeof(raw));
    return raw;
}

float from_bits(std::uint32_t raw) {
    float value = 0.0f;
    std::memcpy(&value, &raw, sizeof(value));
    return value;
}

bool parse_u32(const std::string& text, std::uint32_t& value) {
    if (text.empty() || text[0] == '-') return false;
    try {
        std::size_t used = 0;
        const unsigned long parsed = std::stoul(text, &used, 10);
        if (used != text.size() || parsed > 0xfffffffful) return false;
        value = static_cast<std::uint32_t>(parsed);
        return true;
    } catch (...) {
        return false;
    }
}

bool parse_u64(const std::string& text, std::uint64_t& value) {
    if (text.empty() || text[0] == '-') return false;
    try {
        std::size_t used = 0;
        const unsigned long long parsed = std::stoull(text, &used, 10);
        if (used != text.size()) return false;
        value = static_cast<std::uint64_t>(parsed);
        return true;
    } catch (...) {
        return false;
    }
}

std::vector<std::string> columns(const std::string& line) {
    std::vector<std::string> cells;
    std::istringstream row(line);
    std::string cell;
    while (std::getline(row, cell, '\t')) cells.push_back(cell);
    if (!line.empty() && line.back() == '\t') cells.emplace_back();
    return cells;
}

bool load_trace(const char* path, std::vector<TraceCall>& calls) {
    std::ifstream input(path);
    if (!input) return false;
    std::string line;
    bool first = true;
    bool pending = false;
    std::uint32_t input_bits = 0;
    unsigned slot = 0;
    while (std::getline(input, line)) {
        if (first) {
            first = false;
            continue;
        }
        if (line.empty()) continue;
        const auto cells = columns(line);
        if (cells.size() != 11) return false;
        std::uint32_t kind = 0;
        std::uint32_t value_bits = 0;
        std::uint64_t rcx = 0;
        std::uint64_t rdx = 0;
        if (!parse_u32(cells[2], kind) || !parse_u32(cells[3], value_bits)) return false;
        if (kind == 0) {
            if (pending || !parse_u64(cells[6], rcx) || !parse_u64(cells[7], rdx)) return false;
            if (rdx - rcx == 224) slot = 0;
            else if (rdx - rcx == 272) slot = 1;
            else return false;
            input_bits = value_bits;
            pending = true;
        } else if (kind == 1 || kind == 2) {
            if (!pending || (kind == 1) != (value_bits == 0)) return false;
            calls.push_back(TraceCall{input_bits, value_bits, slot});
            pending = false;
        } else {
            return false;
        }
    }
    return !pending && calls.size() == 1018;
}

bool load_observed(const char* path, ChangeRuns& observed) {
    std::ifstream input(path);
    if (!input) return false;
    std::string line;
    bool first = true;
    std::uint32_t last[4] = {0, 0, 0, 0};
    bool seen[4] = {false, false, false, false};
    while (std::getline(input, line)) {
        if (first) {
            first = false;
            continue;
        }
        if (line.empty()) continue;
        const auto cells = columns(line);
        if (cells.size() != 10) return false;
        std::uint32_t id = 0;
        std::uint32_t sub = 0;
        std::uint32_t value = 0;
        if (!parse_u32(cells[2], id) || !parse_u32(cells[3], sub) ||
            !parse_u32(cells[4], value)) return false;
        if (id < 191 || id > 194 || sub != 0) continue;
        const unsigned index = id - 191;
        if (!seen[index] || value != last[index]) {
            std::vector<std::uint32_t>* streams[] = {
                &observed.f6, &observed.f7, &observed.f8, &observed.f9};
            streams[index]->push_back(value);
            last[index] = value;
            seen[index] = true;
        }
    }
    for (unsigned i = 0; i < 4; ++i) if (!seen[i]) return false;
    return true;
}

struct ReplayResult {
    std::size_t mean_matches = 0;
    ChangeRuns calculated;
    bool all_stats_equal = false;
};

void append_change(std::vector<std::uint32_t>& destination, std::uint32_t value) {
    if (destination.empty() || value != destination.back()) destination.push_back(value);
}

ReplayResult replay(const std::vector<TraceCall>& calls,
                    const ChangeRuns& expected, std::uint32_t seed) {
    PeriodStatBank100 bank;
    bank.reset(seed);
    ReplayResult result;
    result.calculated.f6.push_back(0);
    result.calculated.f7.push_back(0);
    result.calculated.f8.push_back(0);
    result.calculated.f9.push_back(0);
    std::uint32_t last_first_input = 0;
    std::uint32_t first_return = 0;
    for (const auto& call : calls) {
        const float input = from_bits(call.input_bits);
        float actual = 0.0f;
        if (call.slot == 0) {
            actual = bank.insert_first(input);
            last_first_input = call.input_bits;
            first_return = bits(actual);
        } else {
            actual = bank.insert_second(input);
            if (call.input_bits != 0x7f7fffffu) {
                // The four published values are read only after a successful
                // second-slot update.  The first slot's return is held by the
                // caller as F6; moments are taken from physical memory order.
                append_change(result.calculated.f6, first_return);
                append_change(result.calculated.f7,
                              bits(bank.first_moments().stddev));
                append_change(result.calculated.f8, last_first_input);
                append_change(result.calculated.f9,
                              bits(bank.clamped_ten_times_second_stddev()));
            }
        }
        if (bits(actual) == call.return_bits) ++result.mean_matches;
    }
    result.all_stats_equal =
        result.calculated.f6 == expected.f6 &&
        result.calculated.f7 == expected.f7 &&
        result.calculated.f8 == expected.f8 &&
        result.calculated.f9 == expected.f9;
    return result;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "usage: validate_native_avx_ring100 avx_return_trace.tsv live.tsv\n";
        return 2;
    }
    std::vector<TraceCall> calls;
    ChangeRuns observed{};
    if (!load_trace(argv[1], calls) || !load_observed(argv[2], observed)) {
        std::cerr << "FAIL invalid or changed native evidence\n";
        return 2;
    }
    const ReplayResult baseline = replay(calls, observed, 92);
    if (baseline.mean_matches != calls.size()) {
        std::cerr << "FAIL native mean return replay " << baseline.mean_matches
                  << "/" << calls.size() << "\n";
        return 1;
    }
    if (!baseline.all_stats_equal) {
        std::cerr << "FAIL native direct getter change-run replay\n";
        return 1;
    }

    // All 100 physical cursor seeds must reproduce the scalar returns.  Only
    // the measured cursor 92 may reproduce both dispersion streams exactly;
    // seed 91 selects logical traversal 9 and 93 selects logical traversal 7.
    std::size_t exact_stat_seeds = 0;
    std::uint32_t exact_seed = 0;
    std::size_t exact_return_seeds = 0;
    for (std::uint32_t seed = 0; seed < PeriodStatBank100::capacity; ++seed) {
        const ReplayResult trial = replay(calls, observed, seed);
        if (trial.mean_matches == calls.size()) ++exact_return_seeds;
        if (trial.all_stats_equal) {
            ++exact_stat_seeds;
            exact_seed = seed;
        }
    }
    if (exact_return_seeds != 100 || exact_stat_seeds != 1 || exact_seed != 92) {
        std::cerr << "FAIL cursor identifiability\n";
        return 1;
    }

    // The new seed overload changes placement but not reset data or legacy
    // default behaviour.  A rejected insertion still advances the cursor and
    // clears an older valid slot from the shared population without changing
    // binary32 sum subtraction semantics.
    PeriodStatBank100 bank;
    if (bank.next_index() != 0 || bank.total_writes() != 0 || bank.valid_count() != 0) {
        std::cerr << "FAIL legacy reset changed\n";
        return 1;
    }
    bank.reset(192);
    if (bank.next_index() != 92 || bank.total_writes() != 0 || bank.valid_count() != 0 ||
        bank.shared_sum() != 0.0f ||
        bank.first_values()[92] != FLT_MAX || bank.second_values()[99] != FLT_MAX) {
        std::cerr << "FAIL seeded reset contract\n";
        return 1;
    }
    if (bits(bank.insert_first(from_bits(0x3eb75cb4u))) != 0x3eb75cb4u ||
        bank.next_index() != 93 || bank.valid_count() != 1) {
        std::cerr << "FAIL seeded first insertion\n";
        return 1;
    }
    const float first_value = from_bits(0x3eb75cb4u);
    const float expected_second = 0.5f * (first_value + 3.0f);
    const float second = bank.insert_second(3.0f);
    if (bits(second) != bits(expected_second) ||
        bank.next_index() != 94 || bank.total_writes() != 2 || bank.valid_count() != 2) {
        std::cerr << "FAIL seeded second insertion\n";
        return 1;
    }

    // The saved change-run lengths include the initial zero and all distinct
    // nonzero direct readings.  They are checked against the raw live table.
    const std::size_t lengths[] = {observed.f6.size(), observed.f7.size(),
                                   observed.f8.size(), observed.f9.size()};
    const std::size_t expected_lengths[] = {231, 230, 231, 230};
    for (unsigned i = 0; i < 4; ++i) {
        if (lengths[i] != expected_lengths[i]) {
            std::cerr << "FAIL observed change-run dimension\n";
            return 1;
        }
    }
    std::cout << "PASS native_avx_ring100 calls=" << calls.size()
              << " mean_returns=" << baseline.mean_matches << "/" << calls.size()
              << " accepted_publications=230 change_runs=231/230/231/230"
              << " exact_return_seeds=100/100 exact_stat_seeds=" << exact_stat_seeds
              << " exact_seed=" << exact_seed << "\n";
    return 0;
}
