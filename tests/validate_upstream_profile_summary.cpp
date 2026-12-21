#include "vibra/profile_summary.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

using vibra::portable::summarize_shifted_profile;
using vibra::portable::ShiftedProfileSummary;

static int fail(const std::string& message) {
    std::cerr << "FAIL native upstream profile summary: " << message << "\n";
    return 1;
}

static bool unhex(const std::string& text, std::vector<std::uint8_t>& out) {
    if ((text.size() & 1u) != 0) return false;
    out.clear();
    out.reserve(text.size() / 2);
    for (std::size_t i = 0; i < text.size(); i += 2) {
        auto nibble = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            return -1;
        };
        const int a = nibble(text[i]);
        const int b = nibble(text[i + 1]);
        if (a < 0 || b < 0) return false;
        out.push_back(static_cast<std::uint8_t>((a << 4) | b));
    }
    return true;
}

static std::uint32_t load_le32(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) |
           (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[3]) << 24);
}

static bool parse_hex32(const std::string& text, std::uint32_t& out) {
    if (text.size() != 8) return false;
    std::uint32_t value = 0;
    for (char c : text) {
        int n = -1;
        if (c >= '0' && c <= '9') n = c - '0';
        if (c >= 'a' && c <= 'f') n = c - 'a' + 10;
        if (n < 0) return false;
        value = (value << 4) | static_cast<std::uint32_t>(n);
    }
    out = value;
    return true;
}

static std::uint32_t bits_of(float value) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

static float float_from_bits(std::uint32_t bits) {
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

static std::vector<std::string> split_tabs(const std::string& line) {
    std::vector<std::string> fields;
    std::size_t begin = 0;
    while (true) {
        const std::size_t end = line.find('\t', begin);
        fields.push_back(line.substr(begin, end - begin));
        if (end == std::string::npos) break;
        begin = end + 1;
    }
    return fields;
}

static std::vector<std::uint32_t> initial_histogram() {
    std::vector<std::uint32_t> result(256);
    for (std::size_t i = 0; i < result.size(); ++i) {
        result[i] = (0x13572468u + static_cast<std::uint32_t>(i) * 2654435761u) ^
                    (static_cast<std::uint32_t>(i) << 9);
    }
    return result;
}

static bool summary_is_zero(const ShiftedProfileSummary& summary) {
    return bits_of(summary.sum) == 0 && bits_of(summary.maximum) == 0 &&
           summary.maximum_index == 0 && summary.nonzero_count == 0;
}

int main(int argc, char** argv) {
    if (argc != 2) return fail("usage: validate_upstream_profile_summary TESTDATA_DIR");
    const std::string root = argv[1];
    std::ifstream file(root + "/native_upstream_profile_summary_vectors.tsv",
                       std::ios::binary);
    if (!file) return fail("open frozen native vectors");
    std::string line;
    if (!std::getline(file, line)) return fail("missing header");
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.rfind("case\tcount\tbase\t", 0) != 0) return fail("unexpected header");

    std::size_t rows = 0;
    std::size_t exact_summary_fields = 0;
    std::size_t exact_histogram_words = 0;
    std::size_t changed_bins = 0;
    std::size_t wrapped_bins = 0;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        const std::vector<std::string> columns = split_tabs(line);
        if (columns.size() != 10) return fail("capture row does not have ten columns");
        const std::string& name = columns[0];
        std::size_t count = 0;
        std::int64_t base = 0;
        std::int64_t expected_index = 0;
        std::int64_t expected_nonzero = 0;
        try {
            std::size_t used = 0;
            count = std::stoull(columns[1], &used);
            if (used != columns[1].size()) return fail(name + ": count suffix");
            base = std::stoll(columns[2], &used);
            if (used != columns[2].size()) return fail(name + ": base suffix");
            expected_index = std::stoll(columns[7], &used);
            if (used != columns[7].size()) return fail(name + ": index suffix");
            expected_nonzero = std::stoll(columns[8], &used);
            if (used != columns[8].size()) return fail(name + ": nonzero suffix");
        } catch (...) {
            return fail(name + ": numeric parse");
        }
        if (count > 0x7fffffffu || base < std::numeric_limits<std::int32_t>::min() ||
            base > std::numeric_limits<std::int32_t>::max() ||
            expected_nonzero < 0 || expected_nonzero > 0x7fffffff) {
            return fail(name + ": native fixture outside supported domain");
        }
        std::uint32_t expected_sum_bits = 0;
        std::uint32_t expected_maximum_bits = 0;
        if (!parse_hex32(columns[5], expected_sum_bits) ||
            !parse_hex32(columns[6], expected_maximum_bits)) {
            return fail(name + ": bad summary bits");
        }
        std::vector<std::uint8_t> value_bytes;
        std::vector<std::uint8_t> initial_bytes;
        std::vector<std::uint8_t> output_bytes;
        if (!unhex(columns[3], value_bytes) || !unhex(columns[4], initial_bytes) ||
            !unhex(columns[9], output_bytes)) {
            return fail(name + ": non-canonical hex");
        }
        const std::size_t float_count = count == 0 ? 1 : count;
        if (value_bytes.size() != float_count * 4 ||
            initial_bytes.size() != 256 * 4 || output_bytes.size() != 256 * 4) {
            return fail(name + ": wrong captured array size");
        }
        std::vector<float> values(float_count);
        const std::vector<std::uint8_t> original_values = value_bytes;
        for (std::size_t i = 0; i < float_count; ++i) {
            values[i] = float_from_bits(load_le32(value_bytes.data() + i * 4));
        }
        std::vector<std::uint32_t> histogram(256);
        std::vector<std::uint32_t> expected_histogram(256);
        for (std::size_t i = 0; i < 256; ++i) {
            histogram[i] = load_le32(initial_bytes.data() + i * 4);
            expected_histogram[i] = load_le32(output_bytes.data() + i * 4);
            if (histogram[i] != expected_histogram[i]) {
                ++changed_bins;
                if (expected_histogram[i] < histogram[i]) ++wrapped_bins;
            }
        }
        ShiftedProfileSummary summary{7.0f, -8.0f, 9, 10};
        if (!summarize_shifted_profile(
                values.data(), count, static_cast<std::int32_t>(base),
                histogram.data(), summary)) {
            return fail(name + ": supported native row rejected");
        }
        if (bits_of(summary.sum) != expected_sum_bits ||
            bits_of(summary.maximum) != expected_maximum_bits ||
            summary.maximum_index != static_cast<std::int32_t>(expected_index) ||
            summary.nonzero_count != static_cast<std::int32_t>(expected_nonzero)) {
            return fail(name + ": summary differs from direct native capture");
        }
        exact_summary_fields += 4;
        for (std::size_t i = 0; i < 256; ++i) {
            if (histogram[i] != expected_histogram[i]) {
                return fail(name + ": histogram differs at bin " + std::to_string(i));
            }
            ++exact_histogram_words;
        }
        if (value_bytes != original_values) return fail(name + ": portable call mutated values");
        ++rows;
    }
    if (rows != 25 || exact_summary_fields != 100 || exact_histogram_words != 6400) {
        return fail("unexpected native table cardinality");
    }

    std::vector<std::uint32_t> original_hist = initial_histogram();
    std::vector<std::uint32_t> rejected_hist = original_hist;
    std::size_t rejected_contracts = 0;
    auto reject = [&](const float* values, std::size_t count, std::int32_t base,
                      std::uint32_t* histogram, const char* name) -> int {
        ShiftedProfileSummary summary{1.0f, 2.0f, 3, 4};
        if (summarize_shifted_profile(values, count, base, histogram, summary)) {
            return fail(std::string(name) + ": unsupported call was accepted");
        }
        if (!summary_is_zero(summary)) {
            return fail(std::string(name) + ": failed summary was not cleared");
        }
        if (histogram != nullptr && rejected_hist != original_hist) {
            return fail(std::string(name) + ": failed call changed caller histogram");
        }
        ++rejected_contracts;
        return 0;
    };
    float valid[] = {0.5f, 2.0f, -3.0f};
    int status = 0;
    status = reject(nullptr, 2, 0, rejected_hist.data(), "null values");
    if (status) return status;
    status = reject(valid, 2, 0, nullptr, "null histogram");
    if (status) return status;
    status = reject(nullptr, 2, 0, nullptr, "both null");
    if (status) return status;
    status = reject(valid, static_cast<std::size_t>(0x80000000u), 0,
                    rejected_hist.data(), "count INT32_MAX+1");
    if (status) return status;
    status = reject(valid, std::numeric_limits<std::size_t>::max(), 0,
                    rejected_hist.data(), "count SIZE_MAX");
    if (status) return status;
    float nan_value[] = {1.0f, float_from_bits(0x7fc00000u)};
    status = reject(nan_value, 2, 0, rejected_hist.data(), "quiet NaN");
    if (status) return status;
    float positive_infinity[] = {1.0f, float_from_bits(0x7f800000u)};
    status = reject(positive_infinity, 2, 0, rejected_hist.data(), "positive infinity");
    if (status) return status;
    float negative_infinity[] = {1.0f, float_from_bits(0xff800000u)};
    status = reject(negative_infinity, 2, 0, rejected_hist.data(), "negative infinity");
    if (status) return status;
    float positive_overflow[] = {std::numeric_limits<float>::max(),
                                 std::numeric_limits<float>::max()};
    status = reject(positive_overflow, 2, 0, rejected_hist.data(), "positive sum overflow");
    if (status) return status;
    float negative_overflow[] = {-std::numeric_limits<float>::max(),
                                 -std::numeric_limits<float>::max()};
    status = reject(negative_overflow, 2, 0, rejected_hist.data(), "negative sum overflow");
    if (status) return status;
    status = reject(nullptr, 0, 0, rejected_hist.data(), "zero count null values");
    if (status) return status;
    status = reject(valid, 0, 0, nullptr, "zero count null histogram");
    if (status) return status;
    if (rejected_contracts != 12) return fail("unexpected rejected contract count");

    std::cout << "PASS native upstream profile summary rows=" << rows
              << " portable_calls=" << rows
              << " exact_summary_fields=" << exact_summary_fields
              << " exact_histogram_words=" << exact_histogram_words
              << " changed_bins=" << changed_bins
              << " wrapped_bins=" << wrapped_bins
              << " rejected_contracts=" << rejected_contracts << "/12"
              << " all_exact=true\n";
    return 0;
}
