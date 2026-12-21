#include "vibra/signed_spread.hpp"

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

std::uint32_t bits_of(std::int32_t value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, sizeof bits);
    return bits;
}

std::int32_t signed_of(std::uint32_t bits) {
    std::int32_t value;
    std::memcpy(&value, &bits, sizeof value);
    return value;
}

int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool parse_word(std::string_view text, std::uint32_t& word) {
    if (text.size() != 8) return false;
    word = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        const int high = hex_digit(text[i * 2u]);
        const int low = hex_digit(text[i * 2u + 1u]);
        if (high < 0 || low < 0) return false;
        word |= static_cast<std::uint32_t>(high * 16 + low) << (i * 8u);
    }
    return true;
}

std::vector<std::string_view> split_tabs(const std::string& line) {
    std::vector<std::string_view> fields;
    std::string_view remaining(line);
    for (;;) {
        const std::size_t tab = remaining.find('\t');
        if (tab == std::string_view::npos) {
            fields.push_back(remaining);
            return fields;
        }
        fields.push_back(remaining.substr(0, tab));
        remaining.remove_prefix(tab + 1);
    }
}

bool read_line(std::ifstream& input, std::string& line) {
    if (!std::getline(input, line)) return false;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    return true;
}

bool rejected(const std::int32_t* values, std::size_t count, const char* label) {
    std::int32_t result = 1234567;
    const bool ok = vibra::portable::rounded_signed_spread_i32(values, count, result);
    if (ok || result != (std::numeric_limits<std::int32_t>::min)()) {
        std::cerr << "FAIL signed_spread invalid contract: " << label << '\n';
        return false;
    }
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: validate_upstream_signed_spread testdata-dir-or-tsv\n";
        return 2;
    }
    const std::string supplied(argv[1]);
    std::ifstream input(supplied, std::ios::binary);
    std::string line;
    bool have_header = input && read_line(input, line);
    if (!have_header) {
        input.close();
        input.clear();
        input.open(supplied + "/native_upstream_signed_spread_vectors.tsv", std::ios::binary);
        have_header = input && read_line(input, line);
    }
    if (!input) {
        std::cerr << "FAIL signed_spread cannot open frozen vectors\n";
        return 2;
    }
    const std::string header = "case\tcount\tinput_le_hex\tresult_le_hex";
    if (!have_header || line != header) {
        std::cerr << "FAIL signed_spread header mismatch\n";
        return 1;
    }

    std::size_t rows = 0;
    std::size_t input_words = 0;
    std::size_t guards = 0;
    std::size_t exact = 0;
    std::size_t finite = 0;
    std::size_t indefinite = 0;
    std::size_t zero_results = 0;
    std::size_t one_results = 0;
    std::set<std::string> names;
    while (read_line(input, line)) {
        const std::vector<std::string_view> fields = split_tabs(line);
        if (fields.size() != 4 || fields[0].empty() || fields[1].empty() ||
            fields[2].empty() || fields[3].empty()) {
            std::cerr << "FAIL signed_spread malformed row " << rows + 1 << '\n';
            return 1;
        }
        const std::string name(fields[0]);
        if (!names.insert(name).second) {
            std::cerr << "FAIL signed_spread duplicate case " << name << '\n';
            return 1;
        }
        std::size_t count = 0;
        const auto parsed = std::from_chars(
            fields[1].data(), fields[1].data() + fields[1].size(), count);
        if (parsed.ec != std::errc{} || parsed.ptr != fields[1].data() + fields[1].size() ||
            count == 0 || count > static_cast<std::size_t>((std::numeric_limits<std::int32_t>::max)())) {
            std::cerr << "FAIL signed_spread invalid count " << name << '\n';
            return 1;
        }
        if (fields[2].size() != count * 8u) {
            std::cerr << "FAIL signed_spread input length " << name << '\n';
            return 1;
        }
        std::uint32_t expected_bits = 0;
        if (!parse_word(fields[3], expected_bits)) {
            std::cerr << "FAIL signed_spread result hex " << name << '\n';
            return 1;
        }

        constexpr std::uint32_t guard_bits = 0xa5a5a55au;
        std::vector<std::int32_t> guarded(count + 2u, signed_of(guard_bits));
        for (std::size_t i = 0; i < count; ++i) {
            std::uint32_t word_bits = 0;
            if (!parse_word(fields[2].substr(i * 8u, 8u), word_bits)) {
                std::cerr << "FAIL signed_spread noncanonical input hex " << name << '\n';
                return 1;
            }
            guarded[i + 1u] = signed_of(word_bits);
        }
        const std::vector<std::int32_t> before = guarded;
        std::int32_t result = 0x1234567;
        const bool ok = vibra::portable::rounded_signed_spread_i32(
            guarded.data() + 1u, count, result);
        if (!ok) {
            std::cerr << "FAIL signed_spread portable rejected valid row " << name << '\n';
            return 1;
        }
        if (guarded != before) {
            std::cerr << "FAIL signed_spread modified samples or guards " << name << '\n';
            return 1;
        }
        if (bits_of(result) != expected_bits) {
            std::cerr << "FAIL signed_spread mismatch " << name
                      << " expected=" << std::hex << expected_bits
                      << " actual=" << bits_of(result) << std::dec << '\n';
            return 1;
        }
        ++rows;
        ++exact;
        input_words += count;
        guards += 2u;
        if (expected_bits == 0x80000000u) {
            ++indefinite;
        } else {
            ++finite;
            if (expected_bits == 0u) ++zero_results;
            if (expected_bits == 1u) ++one_results;
        }
    }
    if (!input.eof()) {
        std::cerr << "FAIL signed_spread read error\n";
        return 1;
    }

    std::size_t invalid = 0;
    std::int32_t sample = 0;
    const std::size_t huge = static_cast<std::size_t>((std::numeric_limits<std::int32_t>::max)()) + 1u;
    if (rejected(nullptr, 1u, "null_values")) ++invalid;
    if (rejected(&sample, 0u, "zero_count")) ++invalid;
    if (rejected(&sample, huge, "count_intmax_plus_one")) ++invalid;
    if (rejected(&sample, (std::numeric_limits<std::size_t>::max)(), "count_size_max")) ++invalid;

    const bool counts_ok =
        rows == 82u && input_words == 326224u && guards == 164u && exact == 82u &&
        finite == 61u && indefinite == 21u && zero_results == 5u && one_results == 7u &&
        invalid == 4u;
    if (!counts_ok) {
        std::cerr << "FAIL signed_spread regression totals\n";
        return 1;
    }
    std::cout << "PASS upstream_signed_spread rows=" << rows
              << " portable_calls=" << rows
              << " input_words_preserved=" << input_words
              << " guard_words_preserved=" << guards
              << " exact_result_bits=" << exact
              << " finite_results=" << finite
              << " indefinite_int32_min_results=" << indefinite
              << " zero_results=" << zero_results
              << " one_results=" << one_results
              << " invalid_contracts=" << invalid << "/4 all_exact=true\n";
    return 0;
}
