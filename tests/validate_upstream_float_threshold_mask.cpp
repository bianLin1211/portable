#include "vibra/threshold_mask.hpp"

#include <array>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <unordered_set>
#include <vector>

namespace {

constexpr std::uint32_t kGuard = 0xA5A5A55Au;
constexpr std::uint32_t kMask255 = 0x437f0000u;
constexpr const char* kFile = "native_upstream_float_threshold_mask_vectors.tsv";

bool parse_dec(const std::string& text, std::uint32_t& value) {
    if (text.empty()) return false;
    const char* first = text.data();
    const char* last = first + text.size();
    const auto result = std::from_chars(first, last, value);
    return result.ec == std::errc{} && result.ptr == last;
}

bool lower_hex(char c, unsigned& value) {
    if (c >= '0' && c <= '9') value = static_cast<unsigned>(c - '0');
    else if (c >= 'a' && c <= 'f') value = static_cast<unsigned>(c - 'a' + 10);
    else return false;
    return true;
}

std::uint32_t byte_swap(std::uint32_t word) {
    return ((word & 0x000000ffu) << 24) | ((word & 0x0000ff00u) << 8) |
           ((word & 0x00ff0000u) >> 8) | ((word & 0xff000000u) >> 24);
}

bool decode_words(const std::string& text, std::size_t count,
                  std::vector<std::uint32_t>& words) {
    words.clear();
    if (count == 0) return text == "-";
    if (text.size() != count * 8u) return false;
    words.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        std::uint32_t big_endian_text = 0;
        for (std::size_t j = 0; j < 8u; ++j) {
            unsigned nibble = 0;
            if (!lower_hex(text[i * 8u + j], nibble)) return false;
            big_endian_text = (big_endian_text << 4) | nibble;
        }
        words.push_back(byte_swap(big_endian_text));
    }
    return true;
}

std::vector<std::string> split_tabs(const std::string& line) {
    std::vector<std::string> fields;
    std::size_t start = 0;
    for (;;) {
        const std::size_t tab = line.find('\t', start);
        if (tab == std::string::npos) {
            fields.push_back(line.substr(start));
            return fields;
        }
        fields.push_back(line.substr(start, tab - start));
        start = tab + 1;
    }
}

float float_from_bits(std::uint32_t bits) {
    float value;
    std::memcpy(&value, &bits, sizeof value);
    return value;
}

std::uint32_t bits_from_float(float value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, sizeof bits);
    return bits;
}

bool independent_nan(std::uint32_t bits) {
    return (bits & 0x7f800000u) == 0x7f800000u && (bits & 0x007fffffu) != 0u;
}

std::uint32_t independent_key(std::uint32_t bits) {
    if ((bits & 0x7fffffffu) == 0u) bits = 0u;
    return (bits & 0x80000000u) != 0u ? ~bits : bits ^ 0x80000000u;
}

std::uint32_t independent_once(std::uint32_t bits, std::uint32_t threshold) {
    if (independent_nan(bits) || independent_nan(threshold)) return 0u;
    return independent_key(bits) > independent_key(threshold) ? kMask255 : 0u;
}

int fail(const std::string& message) {
    std::cerr << "FAIL upstream_float_threshold_mask " << message << '\n';
    return 1;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return fail("missing testdata directory");
    const std::string path = std::string(argv[1]) + "/" + kFile;
    std::ifstream input(path, std::ios::binary);
    if (!input) return fail("cannot open " + path);
    const std::string expected_header =
        "case\tcolumns\trows\tthreshold_bits\tpointer_offset\tinput_hex\toutput_hex\t"
        "native_tail_extension_hex\tprefix_guard_hex\tsuffix_guard_hex";
    std::string line;
    if (!std::getline(input, line)) return fail("missing header");
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line != expected_header) return fail("header mismatch");

    std::unordered_set<std::string> names;
    std::size_t rows = 0, positive_calls = 0, null_calls = 0, empty_calls = 0;
    std::size_t logical_words = 0, tail_words = 0, unchanged_guard_words = 0;
    std::size_t native_ones = 0, arguments_checked = 0;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::vector<std::string> fields = split_tabs(line);
        if (fields.size() != 10) return fail("row column count");
        const std::string& name = fields[0];
        if (name.empty() || !names.insert(name).second) return fail("duplicate or empty case name");
        std::uint32_t cols = 0, native_rows = 0;
        if (!parse_dec(fields[1], cols) || !parse_dec(fields[2], native_rows)) return fail("dimension syntax");
        if (cols > static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max()) ||
            native_rows > static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max())) {
            return fail("dimension range");
        }
        const std::uint64_t product64 = static_cast<std::uint64_t>(cols) * native_rows;
        if (product64 > static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max())) {
            return fail("product range");
        }
        const std::size_t count = static_cast<std::size_t>(product64);
        std::vector<std::uint32_t> threshold_words;
        if (!decode_words(fields[3], 1, threshold_words)) return fail("threshold bits syntax");
        const std::uint32_t threshold_bits = threshold_words[0];
        const float threshold = float_from_bits(threshold_bits);
        ++rows;
        if (fields[4] == "null") {
            if (count != 0) return fail("non-empty null pointer case");
            for (std::size_t i = 5; i < fields.size(); ++i) {
                if (fields[i] != "-") return fail("null pointer episode has data");
            }
            if (!vibra::portable::threshold_f32_gt_mask255_in_place(nullptr, 0, threshold)) {
                return fail("null empty buffer rejected");
            }
            ++null_calls;
            continue;
        }
        std::uint32_t offset = 0;
        if (!parse_dec(fields[4], offset) || offset > 7) return fail("pointer offset");
        std::vector<std::uint32_t> original, observed, tail, prefix, suffix;
        if (!decode_words(fields[5], count, original) || !decode_words(fields[6], count, observed) ||
            !decode_words(fields[7], 4, tail) || !decode_words(fields[8], 8, prefix) ||
            !decode_words(fields[9], 8, suffix)) {
            return fail("native word field syntax");
        }
        for (std::uint32_t word : prefix) if (word != kGuard) return fail("native prefix guard");
        for (std::uint32_t word : suffix) if (word != kGuard) return fail("native suffix guard");

        for (std::size_t i = 0; i < count; ++i) {
            const std::uint32_t first_pass = independent_once(original[i], threshold_bits);
            const std::uint32_t expected = i < 4u ? first_pass
                                                   : independent_once(first_pass, threshold_bits);
            if (observed[i] != expected) return fail("native output versus independent passes in " + name);
            if (observed[i] == kMask255) ++native_ones;
        }
        if (count == 0) {
            for (std::uint32_t word : tail) if (word != kGuard) return fail("empty native tail");
            ++empty_calls;
        } else {
            const std::uint32_t expected_tail = independent_once(kGuard, threshold_bits);
            for (std::uint32_t word : tail) {
                if (word != expected_tail) return fail("native tail versus one-pass prediction in " + name);
            }
            tail_words += 4;
            ++positive_calls;
        }

        const std::size_t prefix_slots = 8u + offset;
        std::vector<float> storage(prefix_slots + count + 8u, float_from_bits(kGuard));
        for (std::size_t i = 0; i < count; ++i) {
            std::memcpy(storage.data() + prefix_slots + i, &original[i], sizeof(float));
        }
        const bool ok = vibra::portable::threshold_f32_gt_mask255_in_place(
            storage.data() + prefix_slots, count, threshold);
        if (!ok) return fail("portable rejected supported call " + name);
        for (std::size_t i = 0; i < storage.size(); ++i) {
            const std::uint32_t word = bits_from_float(storage[i]);
            if (i >= prefix_slots && i < prefix_slots + count) {
                if (word != observed[i - prefix_slots]) return fail("portable versus native in " + name);
            } else {
                if (word != kGuard) return fail("portable touched outside payload in " + name);
                ++unchanged_guard_words;
            }
        }
        logical_words += count;
        ++arguments_checked;
    }
    if (!input.eof()) return fail("read error");
    if (rows != 55 || positive_calls != 50 || null_calls != 2 || empty_calls != 3 ||
        logical_words != 309296 || tail_words != 200) return fail("unexpected vector totals");

    std::vector<float> rejected(12, float_from_bits(kGuard));
    const std::vector<std::size_t> invalid_counts = {
        1u, 2u, 3u, 5u, 7u, static_cast<std::size_t>(0x80000000u),
        std::numeric_limits<std::size_t>::max()
    };
    std::size_t invalid_contracts = 0;
    for (std::size_t bad_count : invalid_counts) {
        if (vibra::portable::threshold_f32_gt_mask255_in_place(rejected.data(), bad_count, 0.5f)) {
            return fail("invalid count accepted");
        }
        for (float value : rejected) if (bits_from_float(value) != kGuard) return fail("rejected call modified data");
        ++invalid_contracts;
    }
    if (vibra::portable::threshold_f32_gt_mask255_in_place(nullptr, 4, 0.5f)) {
        return fail("null positive count accepted");
    }
    ++invalid_contracts;
    if (!vibra::portable::threshold_f32_gt_mask255_in_place(nullptr, 0, float_from_bits(0x7fc00000u))) {
        return fail("null zero-count rejected");
    }
    if (!vibra::portable::threshold_f32_gt_mask255_in_place(rejected.data(), 0, 0.5f)) {
        return fail("non-null zero-count rejected");
    }
    for (float value : rejected) if (bits_from_float(value) != kGuard) return fail("zero-count modified data");

    std::cout << "PASS upstream_float_threshold_mask rows=" << rows
              << " portable_supported_calls=" << arguments_checked
              << " null_zero_calls=" << null_calls
              << " empty_nonnull_calls=" << empty_calls
              << " native_positive_calls=" << positive_calls
              << " exact_output_words=" << logical_words
              << " native_255_words=" << native_ones
              << " native_tail_words_verified=" << tail_words
              << " portable_protected_guard_words=" << unchanged_guard_words
              << " invalid_contracts=" << invalid_contracts << "/" << (invalid_counts.size() + 1)
              << " all_exact=true\n";
    return 0;
}
