#include "vibra/pair_ramp.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <set>
#include <string>
#include <vector>

namespace {

using Words = std::vector<std::uint32_t>;
constexpr std::uint32_t kGuard = 0xa5a5a55au;
constexpr std::size_t kGuards = 8u;
constexpr std::int32_t kMax = (std::numeric_limits<std::int32_t>::max)();
constexpr std::int32_t kMin = (std::numeric_limits<std::int32_t>::min)();

std::uint32_t pattern(const std::size_t i) {
    return 0xa5a50000u | static_cast<std::uint32_t>(i);
}

std::int32_t signed_word(const std::uint32_t word) {
    std::int32_t result;
    std::memcpy(&result, &word, sizeof(result));
    return result;
}

bool parse_int(const std::string &text, std::int32_t &out) {
    if (text.empty()) return false;
    std::int64_t value = 0;
    const char *first = text.data();
    const char *last = first + text.size();
    const auto result = std::from_chars(first, last, value);
    if (result.ec != std::errc{} || result.ptr != last ||
        value < kMin || value > kMax || std::to_string(value) != text) return false;
    out = static_cast<std::int32_t>(value);
    return true;
}

unsigned hex_digit(const char c) {
    if (c >= '0' && c <= '9') return static_cast<unsigned>(c - '0');
    if (c >= 'a' && c <= 'f') return 10u + static_cast<unsigned>(c - 'a');
    return 99u;
}

bool parse_hex(const std::string &text, Words &out) {
    out.clear();
    if (text == "-") return true;
    if (text.empty() || text.size() % 8u != 0u) return false;
    for (const char c : text) {
        if (hex_digit(c) > 15u) return false;
    }
    for (std::size_t i = 0; i < text.size(); i += 8u) {
        std::uint32_t word = 0;
        for (unsigned byte = 0; byte < 4u; ++byte) {
            const unsigned high = hex_digit(text[i + byte * 2u]);
            const unsigned low = hex_digit(text[i + byte * 2u + 1u]);
            word |= (high << 4 | low) << (byte * 8u);
        }
        out.push_back(word);
    }
    return true;
}

std::vector<std::string> fields(const std::string &line) {
    std::vector<std::string> out;
    std::size_t begin = 0;
    while (true) {
        const std::size_t tab = line.find('\t', begin);
        if (tab == std::string::npos) {
            out.push_back(line.substr(begin));
            break;
        }
        out.push_back(line.substr(begin, tab - begin));
        begin = tab + 1u;
    }
    return out;
}

}  // namespace

int main(int argc, char **argv) {
    if (argc != 2) {
        std::cerr << "usage: validate_upstream_pair_ramp [directory-or-tsv]\n";
        return 64;
    }
    const std::string arg = argv[1];
    std::ifstream input(arg, std::ios::binary);
    std::string line;
    bool have_header = input && static_cast<bool>(std::getline(input, line));
    if (!have_header) {
        input.close();
        input.clear();
        input.open(arg + "/native_upstream_pair_ramp_vectors.tsv", std::ios::binary);
        have_header = input && static_cast<bool>(std::getline(input, line));
    }
    if (!input) {
        std::cerr << "FAIL pair_ramp open vectors\n";
        return 65;
    }
    const char *header = "case\tout_count\tvalue_count\tinput_hex\toutput_hex";
    if (!have_header) return 66;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line != header) {
        std::cerr << "FAIL pair_ramp unexpected header\n";
        return 66;
    }

    std::set<std::string> names;
    std::size_t rows = 0, input_words = 0, observed_span_words = 0;
    std::size_t exact_output_words = 0, changed_words = 0;
    std::size_t positive_calls = 0, observed_output_calls = 0;
    std::size_t negative_output_words = 0, clamped_tail_words = 0;
    bool all_exact = true;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const auto cells = fields(line);
        if (cells.size() != 5u) {
            std::cerr << "FAIL pair_ramp malformed columns\n";
            return 67;
        }
        const std::string &name = cells[0];
        std::int32_t n = 0, m = 0;
        Words vals, observed;
        if (name.empty() || !names.insert(name).second ||
            !parse_int(cells[1], n) || !parse_int(cells[2], m) ||
            !parse_hex(cells[3], vals) || !parse_hex(cells[4], observed)) {
            std::cerr << "FAIL pair_ramp malformed row " << rows << "\n";
            return 67;
        }
        if (m > 1 && vals.size() != static_cast<std::size_t>(m)) {
            std::cerr << "FAIL pair_ramp missing native inputs " << name << "\n";
            return 67;
        }
        if ((vals.empty() && m > 1) || (!vals.empty() && m <= 1 && vals.size() != 1u)) {
            std::cerr << "FAIL pair_ramp unexpected inputs " << name << "\n";
            return 67;
        }
        const std::uint64_t need = m > 1 ? 8u * static_cast<std::uint64_t>(m - 1) + 1u : 0u;
        const std::size_t span = static_cast<std::size_t>(
            std::max<std::uint64_t>(n > 0 ? static_cast<std::uint64_t>(n) : 0u, need));
        const bool null_output = cells[4] == "-";
        if (null_output) {
            if (span != 0u && n > 0) {
                std::cerr << "FAIL pair_ramp missing observation " << name << "\n";
                return 67;
            }
        } else if (observed.size() != span) {
            std::cerr << "FAIL pair_ramp observation length " << name << "\n";
            return 67;
        }

        Words in(vals.size() + 2u * kGuards, kGuard);
        std::copy(vals.begin(), vals.end(), in.begin() + kGuards);
        const Words original_in = in;
        const std::int32_t *values_ptr = vals.empty() ? nullptr
            : reinterpret_cast<const std::int32_t *>(in.data() + kGuards);
        Words out(span + 2u * kGuards, kGuard);
        for (std::size_t i = 0; i < span; ++i) out[kGuards + i] = pattern(i);
        const Words original_out = out;
        std::int32_t *output_ptr = null_output ? nullptr
            : reinterpret_cast<std::int32_t *>(out.data() + kGuards);
        if (!vibra::portable::fill_nonnegative_pair_ramp_i32(output_ptr, values_ptr, n, m)) {
            std::cerr << "FAIL pair_ramp portable rejected " << name << "\n";
            return 68;
        }
        for (std::size_t i = 0; i < kGuards; ++i) {
            if (out[i] != kGuard || out[kGuards + span + i] != kGuard) {
                std::cerr << "FAIL pair_ramp portable guard " << name << "\n";
                return 69;
            }
        }
        if (in != original_in) {
            std::cerr << "FAIL pair_ramp portable modified inputs " << name << "\n";
            return 69;
        }
        if (!null_output) {
            ++observed_output_calls;
            exact_output_words += span;
            for (std::size_t i = 0; i < span; ++i) {
                const std::uint32_t actual = out[kGuards + i];
                if (actual != observed[i]) {
                    std::cerr << "FAIL pair_ramp native/portable mismatch " << name
                              << " index=" << i << "\n";
                    all_exact = false;
                }
                if (actual != pattern(i)) ++changed_words;
                if (actual != pattern(i) && actual > 0x7fffffffu) ++negative_output_words;
                if (i >= static_cast<std::size_t>(n > 0 ? n : 0) && actual == pattern(i)) {
                    ++clamped_tail_words;
                }
            }
        } else if (out != original_out) {
            std::cerr << "FAIL pair_ramp unexpected storage access " << name << "\n";
            return 69;
        }
        if (n > 0) ++positive_calls;
        ++rows;
        input_words += vals.size();
        observed_span_words += span;
        if (!all_exact) return 1;
    }
    if (rows != 40u || input_words != 127u || observed_span_words != 889u ||
        exact_output_words != 854u || positive_calls != 30u || observed_output_calls != 33u) {
        std::cerr << "FAIL pair_ramp frozen coverage counts rows=" << rows
                  << " input=" << input_words << " spans=" << observed_span_words
                  << " exact=" << exact_output_words << " positive=" << positive_calls
                  << " observed=" << observed_output_calls << "\n";
        return 1;
    }

    std::size_t invalid = 0;
    Words probe(64);
    for (std::size_t i = 0; i < probe.size(); ++i) probe[i] = pattern(i);
    const Words pristine = probe;
    const auto reject = [&](const char *label, std::int32_t *out, const std::int32_t *vals,
                            const std::int32_t n, const std::int32_t m) {
        const bool ok = !vibra::portable::fill_nonnegative_pair_ramp_i32(out, vals, n, m);
        if (!ok || probe != pristine) {
            std::cerr << "FAIL pair_ramp invalid contract " << label << "\n";
            return false;
        }
        ++invalid;
        return true;
    };
    std::int32_t *out = reinterpret_cast<std::int32_t *>(probe.data());
    const Words small{5u, 7u, 11u};
    const auto *vals = reinterpret_cast<const std::int32_t *>(small.data());
    std::vector<std::uint8_t> misaligned_out(256, 0xa5);
    auto *bad_out = reinterpret_cast<std::int32_t *>(misaligned_out.data() + 1u);
    if (!reject("null_output_for_positive_count", nullptr, nullptr, 5, 0) ||
        !reject("output_over_limit", out, nullptr, 536870912, 0) ||
        !reject("output_intmax", out, nullptr, kMax, 0) ||
        !reject("values_over_limit", nullptr, vals, 0, 268435457) ||
        !reject("values_intmax", out, vals, 0, kMax) ||
        !reject("null_values_readable", out, nullptr, 9, 3) ||
        !reject("null_values_nonpositive_output", nullptr, nullptr, 0, 3) ||
        !reject("null_output_with_values", nullptr, vals, 17, 3) ||
        !reject("misaligned_output", bad_out, nullptr, 5, 0) ||
        !reject("misaligned_values", out, bad_out, 17, 3) ||
        !reject("identical_input_output", out, out, 17, 3) ||
        !reject("input_inside_output", out, out + 3, 17, 3) ||
        !reject("output_inside_input", out + 1, out, 17, 3)) return 1;
    if (!std::all_of(misaligned_out.begin(), misaligned_out.end(),
                     [](const std::uint8_t v) { return v == 0xa5u; })) return 1;

    std::size_t algebra = 0;
    Words adjacent(64, kGuard);
    // Explicitly adjacent, disjoint storage: output then input, then reverse.
    adjacent[17] = 5u; adjacent[18] = 7u;
    if (!vibra::portable::fill_nonnegative_pair_ramp_i32(
            reinterpret_cast<std::int32_t *>(adjacent.data()),
            reinterpret_cast<const std::int32_t *>(adjacent.data() + 17), 17, 2)) return 1;
    for (std::uint32_t j = 0; j < 9u; ++j) {
        if (adjacent[j] != (8u - j) * 5u + j * 7u + 4u) return 1;
    }
    for (std::size_t i = 9; i < 17; ++i) if (adjacent[i] != 0xffffffffu) return 1;
    if (adjacent[17] != 5u || adjacent[18] != 7u) return 1;
    for (std::size_t i = 0; i < 9; ++i) if (adjacent[19 + i] != kGuard) return 1;
    ++algebra;

    adjacent.assign(64, kGuard);
    adjacent[0] = 11u; adjacent[1] = 13u;
    if (!vibra::portable::fill_nonnegative_pair_ramp_i32(
            reinterpret_cast<std::int32_t *>(adjacent.data() + 3),
            reinterpret_cast<const std::int32_t *>(adjacent.data()), 25, 2)) return 1;
    for (std::uint32_t j = 0; j < 9u; ++j) {
        if (adjacent[3 + j] != (8u - j) * 11u + j * 13u + 4u) return 1;
    }
    for (std::size_t i = 12; i < 28; ++i) if (adjacent[i] != 0xffffffffu) return 1;
    for (std::size_t i = 28; i < adjacent.size(); ++i) if (adjacent[i] != kGuard) return 1;
    ++algebra;

    adjacent.assign(32, kGuard);
    if (!vibra::portable::fill_nonnegative_pair_ramp_i32(
            reinterpret_cast<std::int32_t *>(adjacent.data()), nullptr, 9, kMin)) return 1;
    for (std::size_t i = 0; i < 9; ++i) if (adjacent[i] != 0xffffffffu) return 1;
    for (std::size_t i = 9; i < adjacent.size(); ++i) if (adjacent[i] != kGuard) return 1;
    ++algebra;

    if (!all_exact || invalid != 13u || algebra != 3u) return 1;
    std::cout << "PASS upstream_pair_ramp rows=" << rows
              << " portable_calls=" << rows
              << " input_words_preserved=" << input_words
              << " exact_output_words=" << exact_output_words
              << " observed_span_words=" << observed_span_words
              << " changed_words=" << changed_words
              << " negative_output_words=" << negative_output_words
              << " positive_calls=" << positive_calls
              << " observed_output_calls=" << observed_output_calls
              << " clamped_tail_words=" << clamped_tail_words
              << " invalid_contracts=" << invalid << "/13"
              << " algebra_cases=" << algebra << "/3 all_exact=true\n";
    return 0;
}
