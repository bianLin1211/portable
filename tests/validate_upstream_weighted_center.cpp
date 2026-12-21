#include "vibra/weighted_center.hpp"

#include <charconv>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr std::uint32_t kGuardBits = 0xA5A5A55Au;
constexpr std::int32_t kSentinel = static_cast<std::int32_t>(kGuardBits);

bool parse_i32(std::string_view text, std::int32_t& value) {
    int parsed = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), parsed);
    if (result.ec != std::errc() || result.ptr != text.data() + text.size() ||
        parsed < std::numeric_limits<std::int32_t>::min() ||
        parsed > std::numeric_limits<std::int32_t>::max()) {
        return false;
    }
    value = static_cast<std::int32_t>(parsed);
    return true;
}

int hex_nibble(char ch) {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    return -1;
}

bool decode_words(std::string_view hex, std::size_t word_count,
                  std::vector<std::uint32_t>& words) {
    if (hex.size() != word_count * 8 || hex.size() % 8 != 0) {
        return false;
    }
    words.resize(word_count);
    for (std::size_t i = 0; i < word_count; ++i) {
        std::uint32_t value = 0;
        for (std::size_t j = 0; j < 4; ++j) {
            const int high = hex_nibble(hex[i * 8 + j * 2]);
            const int low = hex_nibble(hex[i * 8 + j * 2 + 1]);
            if (high < 0 || low < 0) {
                return false;
            }
            value |= static_cast<std::uint32_t>(high * 16 + low) << (j * 8);
        }
        words[i] = value;
    }
    return true;
}

bool decode_one(std::string_view hex, std::uint32_t& value) {
    std::vector<std::uint32_t> words;
    if (!decode_words(hex, 1, words)) {
        return false;
    }
    value = words[0];
    return true;
}

float as_float(std::uint32_t bits) {
    float value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

std::uint32_t as_bits(float value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

bool call(const float* values, std::int32_t count, std::int32_t initial,
          std::int32_t iteration, std::int32_t expected) {
    std::int32_t result = kSentinel;
    if (!vibra::portable::weighted_index_center_f32(values, count, initial,
                                                    iteration, result) ||
        result != expected) {
        return false;
    }
    return true;
}

bool expect_failure(const float* values, std::int32_t count,
                    std::int32_t initial, std::int32_t iteration) {
    std::int32_t result = kSentinel;
    return !vibra::portable::weighted_index_center_f32(values, count, initial,
                                                       iteration, result) &&
           result == kSentinel;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc > 2) {
        return 2;
    }
    std::string input_path;
    if (argc == 1) {
        input_path = "native_upstream_weighted_center_vectors.tsv";
    } else {
        input_path = argv[1];
        if (!input_path.empty() && input_path.back() != '/' && input_path.back() != '\\') {
            input_path += '/';
        }
        input_path += "native_upstream_weighted_center_vectors.tsv";
    }
    std::ifstream input(input_path, std::ios::binary);
    if (!input) {
        return 3;
    }

    std::string line;
    if (!std::getline(input, line) ||
        line != "case\tcount\tinitial\titerations\tresult_le_hex\tinput_le_hex") {
        return 4;
    }
    std::size_t rows = 0;
    std::size_t input_words = 0;
    std::size_t guard_words = 0;
    std::size_t negative_initial_requests = 0;
    std::size_t zero_results = 0;
    std::size_t nonzero_results = 0;
    std::size_t instant_returns = 0;
    std::int32_t max_count = 0;
    std::vector<std::string> names;
    std::vector<std::uint32_t> bits;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        const std::size_t first = line.find('\t');
        const std::size_t second = first == std::string::npos ? first : line.find('\t', first + 1);
        const std::size_t third = second == std::string::npos ? second : line.find('\t', second + 1);
        const std::size_t fourth = third == std::string::npos ? third : line.find('\t', third + 1);
        const std::size_t fifth = fourth == std::string::npos ? fourth : line.find('\t', fourth + 1);
        if (fifth == std::string::npos || line.find('\t', fifth + 1) != std::string::npos) {
            return 5;
        }
        const std::string name = line.substr(0, first);
        const std::string count_text = line.substr(first + 1, second - first - 1);
        const std::string initial_text = line.substr(second + 1, third - second - 1);
        const std::string iteration_text = line.substr(third + 1, fourth - third - 1);
        const std::string result_text = line.substr(fourth + 1, fifth - fourth - 1);
        const std::string input_text = line.substr(fifth + 1);
        std::int32_t count = 0;
        std::int32_t initial = 0;
        std::int32_t iteration = 0;
        std::uint32_t result_bits = 0;
        if (name.empty() || !parse_i32(count_text, count) || count < 0 ||
            !parse_i32(initial_text, initial) || !parse_i32(iteration_text, iteration) ||
            !decode_one(result_text, result_bits)) {
            return 6;
        }
        for (const auto& old_name : names) {
            if (old_name == name) {
                return 7;
            }
        }
        names.push_back(name);
        if (count == 0) {
            if (input_text != "-") {
                return 8;
            }
            bits.clear();
        } else if (!decode_words(input_text, static_cast<std::size_t>(count), bits)) {
            return 8;
        }

        const std::size_t guarded_words = bits.size() + 16;
        std::vector<std::uint32_t> guarded(guarded_words, kGuardBits);
        for (std::size_t i = 0; i < bits.size(); ++i) {
            guarded[i + 8] = bits[i];
        }
        std::vector<float> values(guarded_words);
        for (std::size_t i = 0; i < guarded_words; ++i) {
            values[i] = as_float(guarded[i]);
        }
        const float* const payload = count == 0 ? nullptr : values.data() + 8;
        std::int32_t result = kSentinel;
        if (!vibra::portable::weighted_index_center_f32(payload, count, initial, iteration, result)) {
            return 9;
        }
        if (static_cast<std::uint32_t>(result) != result_bits) {
            std::cerr << "FAIL weighted_center " << name << " expected=" << result_bits
                      << " actual=" << static_cast<std::uint32_t>(result) << '\n';
            return 10;
        }
        for (std::size_t i = 0; i < guarded.size(); ++i) {
            if (as_bits(values[i]) != guarded[i]) {
                return 11;
            }
        }
        ++rows;
        input_words += bits.size();
        guard_words += 16;
        max_count = count > max_count ? count : max_count;
        if (initial < 0) {
            ++negative_initial_requests;
        }
        if (iteration > 10) {
            ++instant_returns;
        }
        if (result == 0) {
            ++zero_results;
        } else {
            ++nonzero_results;
        }
    }
    if (!input.eof()) {
        return 12;
    }

    const std::uint32_t nan_bits = 0x7FC00000u;
    const std::uint32_t inf_bits = 0x7F800000u;
    const std::uint32_t minus_one_bits = 0xBF800000u;
    const std::uint32_t max_finite_bits = 0x7F7FFFFFu;
    const float nan_value = as_float(nan_bits);
    const float infinite_value = as_float(inf_bits);
    const float minus_one = as_float(minus_one_bits);
    const float one = 1.0f;
    int failures = 0;
    failures += expect_failure(nullptr, 4, -1, 0) ? 0 : 1;
    failures += expect_failure(&one, -1, -1, 0) ? 0 : 1;
    failures += expect_failure(&one, 1, 2, 0) ? 0 : 1;
    failures += expect_failure(&one, 0, 1, 0) ? 0 : 1;
    failures += expect_failure(&nan_value, 1, -1, 0) ? 0 : 1;
    failures += expect_failure(&infinite_value, 1, -1, 0) ? 0 : 1;
    failures += expect_failure(&minus_one, 1, -1, 0) ? 0 : 1;
    const float max_values[] = {as_float(max_finite_bits), as_float(max_finite_bits)};
    failures += expect_failure(max_values, 2, -1, 0) ? 0 : 1;
    std::vector<float> weighted_overflow(100, as_float(0x79800000u));
    failures += expect_failure(weighted_overflow.data(), 100, -1, 0) ? 0 : 1;
    failures += expect_failure(nullptr, 8, -1, 11) ? 0 : 1;
    constexpr int kInvalidContracts = 10;

    int algebra_failures = 0;
    algebra_failures += call(nullptr, 0, -1, -1, 0) ? 0 : 1;
    algebra_failures += call(nullptr, 0, 0, 0, 0) ? 0 : 1;
    algebra_failures += call(nullptr, 0, 7, 11, 7) ? 0 : 1;
    algebra_failures += call(nullptr, 0, -7, 11, -7) ? 0 : 1;
    algebra_failures += call(&nan_value, 1, 123, 11, 123) ? 0 : 1;
    algebra_failures += call(&nan_value, 1, -123, 11, -123) ? 0 : 1;
    algebra_failures += call(&one, 1, 0, 0, 0) ? 0 : 1;
    algebra_failures += call(&one, 1, 1, 0, 1) ? 0 : 1;
    constexpr int kAlgebraCases = 8;

    const bool counts_match = rows == 829 && input_words == 2278815 && guard_words == 13264 &&
                              negative_initial_requests == 152 && zero_results == 78 &&
                              nonzero_results == 751 && max_count == 65536 && instant_returns == 76;
    if (failures != 0 || algebra_failures != 0 || !counts_match) {
        std::cerr << "FAIL weighted_center rows=" << rows << " invalid_failures=" << failures
                  << " algebra_failures=" << algebra_failures << '\n';
        return 13;
    }
    std::cout << "PASS upstream_weighted_center rows=" << rows << " input_words_preserved=" << input_words
              << " guard_words_preserved=" << guard_words << " negative_initial_requests=" << negative_initial_requests
              << " zero_results=" << zero_results << " nonzero_results=" << nonzero_results
              << " max_count=" << max_count << " instant_returns=" << instant_returns
              << " invalid_contracts=" << kInvalidContracts << '/' << kInvalidContracts
              << " algebra_cases=" << kAlgebraCases << '/' << kAlgebraCases << " all_exact=true\n";
    return 0;
}
