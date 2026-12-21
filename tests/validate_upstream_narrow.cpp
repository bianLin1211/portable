#include "vibra/frame.hpp"

#include <array>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

using namespace vibra::portable;

namespace {

int hex_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool parse_hex_u32(const std::string& text, std::size_t offset,
                   std::uint32_t& value) {
    value = 0;
    for (int i = 0; i < 8; ++i) {
        const int digit = hex_nibble(text[offset + i]);
        if (digit < 0) return false;
        value = (value << 4) | static_cast<std::uint32_t>(digit);
    }
    return true;
}

bool parse_hex_u16(const std::string& text, std::size_t offset,
                   std::uint16_t& value) {
    value = 0;
    for (int i = 0; i < 4; ++i) {
        const int digit = hex_nibble(text[offset + i]);
        if (digit < 0) return false;
        value = static_cast<std::uint16_t>((value << 4) | digit);
    }
    return true;
}

bool parse_count(const std::string& text, std::size_t& value) {
    if (text.empty()) return false;
    value = 0;
    for (char c : text) {
        if (c < '0' || c > '9') return false;
        const std::size_t digit = static_cast<std::size_t>(c - '0');
        if (value > (std::numeric_limits<std::size_t>::max() - digit) / 10u)
            return false;
        value = value * 10u + digit;
    }
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: validate_upstream_narrow TESTDATA_DIR\n";
        return 2;
    }
    std::ifstream in(std::string(argv[1]) + "/native_upstream_narrow_vectors.tsv",
                     std::ios::binary);
    if (!in) {
        std::cerr << "FAIL upstream_narrow cannot open native vector table\n";
        return 1;
    }
    std::string header;
    if (!std::getline(in, header) ||
        header != "case\tcount\tinput_bits32_hex\toutput_low16_hex") {
        std::cerr << "FAIL upstream_narrow unexpected header\n";
        return 1;
    }

    const std::array<const char*, 7> expected_names = {
        "empty", "lane_edges", "integers_full_word", "half_ties_full_word",
        "quarter_steps", "limits_and_specials", "state_space_samples"};
    std::array<bool, 65536> seen{};
    std::size_t rows = 0;
    std::size_t native_words = 0;
    std::size_t exact_words = 0;
    std::size_t unchanged_source_words = 0;
    std::size_t guarded_words = 0;
    std::string line;
    while (std::getline(in, line)) {
        if (rows >= expected_names.size()) {
            std::cerr << "FAIL upstream_narrow unexpected extra row\n";
            return 1;
        }
        std::array<std::string, 4> fields;
        std::size_t begin = 0;
        for (std::size_t field = 0; field < fields.size(); ++field) {
            const std::size_t tab = line.find('\t', begin);
            if ((field + 1 < fields.size() && tab == std::string::npos) ||
                (field + 1 == fields.size() && tab != std::string::npos)) {
                std::cerr << "FAIL upstream_narrow malformed fields\n";
                return 1;
            }
            fields[field] = line.substr(begin, tab - begin);
            begin = tab + 1;
        }
        if (fields[0] != expected_names[rows]) {
            std::cerr << "FAIL upstream_narrow unexpected case order\n";
            return 1;
        }
        std::size_t count = 0;
        if (!parse_count(fields[1], count) || count > 0x7fffffffu / 4u ||
            fields[2].size() != count * 8u || fields[3].size() != count * 4u) {
            std::cerr << "FAIL upstream_narrow malformed count or lengths\n";
            return 1;
        }

        std::vector<std::uint32_t> input_bits(count);
        // The portable contract rejects null pointers even for a zero count,
        // as did the preceding widen helper's tests. Supply a real dummy
        // source for the captured zero-length native call.
        std::vector<float> source(count == 0 ? 8u : count);
        for (std::size_t i = 0; i < count; ++i) {
            if (!parse_hex_u32(fields[2], i * 8u, input_bits[i])) {
                std::cerr << "FAIL upstream_narrow malformed input hex\n";
                return 1;
            }
        }
        if (count != 0)
            std::memcpy(source.data(), input_bits.data(), count * sizeof(float));
        std::vector<std::uint16_t> expected(count);
        for (std::size_t i = 0; i < count; ++i) {
            if (!parse_hex_u16(fields[3], i * 4u, expected[i])) {
                std::cerr << "FAIL upstream_narrow malformed output hex\n";
                return 1;
            }
        }

        constexpr std::uint16_t kGuard = 0xa55au;
        std::vector<std::uint16_t> target(count + 16u, kGuard);
        std::size_t written = 123456789u;
        const bool ok =
            narrow_f32_to_u16_low16(source.data(), count, target.data() + 8u, written);
        if (!ok || written != count) {
            std::cerr << "FAIL upstream_narrow call failed for " << fields[0] << '\n';
            return 1;
        }
        for (std::size_t i = 0; i < 8u; ++i) {
            if (target[i] != kGuard || target[8u + count + i] != kGuard) {
                std::cerr << "FAIL upstream_narrow guard changed for " << fields[0] << '\n';
                return 1;
            }
            guarded_words += 2u;  // One leading and one trailing guard word.
        }
        for (std::size_t i = 0; i < count; ++i) {
            if (target[8u + i] != expected[i]) {
                std::cerr << "FAIL upstream_narrow row " << fields[0] << " index "
                          << i << " expected=" << expected[i]
                          << " actual=" << target[8u + i] << '\n';
                return 1;
            }
            ++exact_words;
            seen[target[8u + i]] = true;
        }
        native_words += count;
        if (count != 0) {
            std::vector<std::uint32_t> after(count);
            std::memcpy(after.data(), source.data(), count * sizeof(float));
            for (std::size_t i = 0; i < count; ++i) {
                if (after[i] != input_bits[i]) {
                    std::cerr << "FAIL upstream_narrow source modified\n";
                    return 1;
                }
                ++unchanged_source_words;
            }
        }
        ++rows;
    }
    if (!in.eof() || rows != expected_names.size()) {
        std::cerr << "FAIL upstream_narrow incomplete vector table\n";
        return 1;
    }
    std::size_t distinct = 0;
    for (bool present : seen) distinct += present ? 1u : 0u;
    if (distinct != 65536u) {
        std::cerr << "FAIL upstream_narrow word coverage incomplete\n";
        return 1;
    }

    constexpr std::uint16_t kGuard = 0xa55au;
    std::array<float, 8> dummy_source{};
    std::array<std::uint16_t, 8> guard_target;
    std::size_t written = 777u;
    for (int which = 0; which < 2; ++which) {
        guard_target.fill(kGuard);
        const float* source = which == 0 ? nullptr : dummy_source.data();
        std::uint16_t* output = which == 0 ? guard_target.data() : nullptr;
        if (narrow_f32_to_u16_low16(source, 8u, output, written) || written != 0) {
            std::cerr << "FAIL upstream_narrow null pointer accepted\n";
            return 1;
        }
        for (std::uint16_t word : guard_target)
            if (word != kGuard) {
                std::cerr << "FAIL upstream_narrow null call modified guard\n";
                return 1;
            }
    }
    for (int which = 0; which < 2; ++which) {
        guard_target.fill(kGuard);
        const float* source = which == 0 ? nullptr : dummy_source.data();
        std::uint16_t* output = which == 0 ? guard_target.data() : nullptr;
        if (narrow_f32_to_u16_low16(source, 0u, output, written) || written != 0) {
            std::cerr << "FAIL upstream_narrow accepted null with zero count\n";
            return 1;
        }
        for (std::uint16_t word : guard_target)
            if (word != kGuard) {
                std::cerr << "FAIL upstream_narrow null zero call modified guard\n";
                return 1;
            }
    }
    const std::array<std::size_t, 10> bad_counts = {
        1u, 2u, 3u, 4u, 5u, 6u, 7u, 9u, 0x80000000u, 0x80000008u};
    for (std::size_t bad : bad_counts) {
        guard_target.fill(kGuard);
        written = 777u;
        if (narrow_f32_to_u16_low16(dummy_source.data(), bad, guard_target.data(), written) ||
            written != 0) {
            std::cerr << "FAIL upstream_narrow unsupported count accepted: " << bad << '\n';
            return 1;
        }
        for (std::uint16_t word : guard_target)
            if (word != kGuard) {
                std::cerr << "FAIL upstream_narrow rejected call modified guard\n";
                return 1;
            }
    }

    std::cout << "PASS upstream_narrow rows=" << rows
              << " native_calls=" << rows
              << " exact_words=" << exact_words
              << " exact_output_bytes=" << exact_words * 2u
              << " source_in_words_unchanged=" << unchanged_source_words
              << " distinct_output_values=" << distinct
              << " guarded_words=" << guarded_words
              << " unsupported_counts_rejected=" << bad_counts.size() << '/' << bad_counts.size()
              << " null_contracts=4/4 all_exact=true\n";
    return native_words == exact_words ? 0 : 1;
}
