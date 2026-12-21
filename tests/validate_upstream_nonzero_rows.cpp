#include "vibra/nonzero_rows.hpp"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace {

constexpr std::uint32_t kGuard = 0xa5a5a55au;
constexpr std::size_t kGuardWords = 16;

int fail(const std::string& message) {
    std::cerr << "FAIL upstream_nonzero_rows " << message << '\n';
    return 1;
}

int hex_nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool decode_words(std::string_view text, std::vector<std::uint32_t>& words) {
    if (text.empty() || text.size() % 8u != 0u) return false;
    words.resize(text.size() / 8u);
    for (std::size_t i = 0; i < words.size(); ++i) {
        std::uint32_t value = 0;
        for (unsigned byte = 0; byte < 4u; ++byte) {
            const std::size_t p = i * 8u + byte * 2u;
            const int hi = hex_nibble(text[p]);
            const int lo = hex_nibble(text[p + 1u]);
            if (hi < 0 || lo < 0) return false;
            value |= static_cast<std::uint32_t>(hi * 16 + lo) << (byte * 8u);
        }
        words[i] = value;
    }
    return true;
}

template <typename T>
bool parse_signed(std::string_view text, T& value) {
    if (text.empty()) return false;
    const char* first = text.data();
    const char* last = first + text.size();
    const auto result = std::from_chars(first, last, value, 10);
    return result.ec == std::errc{} && result.ptr == last &&
           text == std::to_string(value);
}

bool parse_size(std::string_view text, std::size_t& value) {
    if (text.empty() || text[0] == '+' || text[0] == '-') return false;
    const char* first = text.data();
    const char* last = first + text.size();
    const auto result = std::from_chars(first, last, value, 10);
    return result.ec == std::errc{} && result.ptr == last &&
           text == std::to_string(value);
}

bool split_fields(const std::string& line, std::vector<std::string_view>& fields) {
    fields.clear();
    std::size_t start = 0;
    while (true) {
        const std::size_t tab = line.find('\t', start);
        if (tab == std::string::npos) {
            fields.push_back(std::string_view(line).substr(start));
            break;
        }
        fields.push_back(std::string_view(line).substr(start, tab - start));
        start = tab + 1u;
    }
    return fields.size() == 7u;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return fail("usage: validate_upstream_nonzero_rows TESTDATA_DIR");
    const std::string supplied = argv[1];
    std::ifstream input(supplied, std::ios::binary);
    std::string line;
    bool have_header = input && static_cast<bool>(std::getline(input, line));
    if (!have_header) {
        input.close();
        input.clear();
        input.open(supplied + "/native_upstream_nonzero_row_vectors.tsv",
                   std::ios::binary);
        have_header = input && static_cast<bool>(std::getline(input, line));
    }
    if (!have_header) return fail("cannot read frozen native vectors");
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const std::string header =
        "case\twidth\trows\tsource_offset_words\tcount_offset_words"
        "\tinput_hex\toutput_hex";
    if (line != header) return fail("unexpected frozen header");

    std::size_t cases = 0;
    std::size_t positive_cases = 0;
    std::size_t nonpositive_cases = 0;
    std::size_t overlapping_cases = 0;
    std::size_t disjoint_cases = 0;
    std::size_t exact_words = 0;
    std::size_t changed_words = 0;
    std::size_t guards_preserved = 0;
    std::size_t full_frames = 0;
    std::unordered_set<std::string> names;
    std::vector<std::string_view> fields;
    std::vector<std::uint32_t> frozen_input;
    std::vector<std::uint32_t> frozen_actual;
    std::vector<std::uint32_t> workspace;

    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) return fail("unexpected empty line");
        ++cases;
        if (!split_fields(line, fields)) return fail("row does not have seven fields");
        const std::string name(fields[0]);
        if (name.empty() || !names.insert(name).second) {
            return fail("empty or duplicate case name");
        }
        std::int32_t width = 0;
        std::int32_t rows = 0;
        std::size_t source_offset = 0;
        std::size_t count_offset = 0;
        if (!parse_signed(fields[1], width) || !parse_signed(fields[2], rows) ||
            !parse_size(fields[3], source_offset) ||
            !parse_size(fields[4], count_offset)) {
            return fail(name + ": malformed integer field");
        }
        if (!decode_words(fields[5], frozen_input) ||
            !decode_words(fields[6], frozen_actual)) {
            return fail(name + ": malformed lowercase little-endian word hex");
        }
        if (frozen_input.size() != frozen_actual.size() ||
            frozen_input.size() < 2u * kGuardWords) {
            return fail(name + ": mismatched or too-short word workspace");
        }
        for (std::size_t i = 0; i < kGuardWords; ++i) {
            if (frozen_input[i] != kGuard ||
                frozen_input[frozen_input.size() - 1u - i] != kGuard ||
                frozen_actual[i] != kGuard ||
                frozen_actual[frozen_actual.size() - 1u - i] != kGuard) {
                return fail(name + ": malformed native prefix/suffix guards");
            }
        }
        workspace = frozen_input;
        if (width > 0 && rows > 0) {
            ++positive_cases;
            const std::uint64_t total =
                static_cast<std::uint64_t>(static_cast<std::uint32_t>(width)) *
                static_cast<std::uint64_t>(static_cast<std::uint32_t>(rows));
            const std::uint64_t source_end = source_offset + total;
            const std::uint64_t count_end = count_offset +
                                            static_cast<std::uint64_t>(
                                                static_cast<std::uint32_t>(rows));
            const std::uint64_t data_end = workspace.size() - kGuardWords;
            if (source_offset < kGuardWords || count_offset < kGuardWords ||
                source_end > data_end || count_end > data_end) {
                return fail(name + ": frozen offsets outside data region");
            }
            if (std::max<std::uint64_t>(source_offset, count_offset) <
                std::min(source_end, count_end)) {
                ++overlapping_cases;
            } else {
                ++disjoint_cases;
            }
            if (!vibra::portable::accumulate_nonzero_rows_u32(
                    workspace.data() + source_offset, width, rows,
                    workspace.data() + count_offset)) {
                return fail(name + ": portable rejected a valid frozen geometry");
            }
            if (width == 640 && rows == 480) ++full_frames;
        } else {
            ++nonpositive_cases;
            if (source_offset != kGuardWords || count_offset != kGuardWords) {
                return fail(name + ": nonpositive fixture is not a guarded probe");
            }
            if (!vibra::portable::accumulate_nonzero_rows_u32(
                    workspace.data() + source_offset, width, rows,
                    workspace.data() + count_offset)) {
                return fail(name + ": nonpositive geometry was not a successful no-op");
            }
            if (!vibra::portable::accumulate_nonzero_rows_u32(
                    nullptr, width, rows, nullptr)) {
                return fail(name + ": null nonpositive geometry must succeed without work");
            }
        }
        for (std::size_t i = 0; i < workspace.size(); ++i) {
            if (workspace[i] != frozen_actual[i]) {
                return fail(name + ": portable mismatch at word " + std::to_string(i));
            }
            if (frozen_actual[i] != frozen_input[i]) ++changed_words;
        }
        for (std::size_t i = 0; i < kGuardWords; ++i) {
            if (workspace[i] != kGuard ||
                workspace[workspace.size() - 1u - i] != kGuard) {
                return fail(name + ": portable modified a guarded boundary word");
            }
        }
        guards_preserved += 2u * kGuardWords;
        exact_words += workspace.size();
    }
    if (!input.eof()) return fail("frozen vector read error");
    if (cases != 50u || positive_cases != 44u || nonpositive_cases != 6u ||
        overlapping_cases != 12u || disjoint_cases != 32u ||
        exact_words != 314229u || changed_words != 643u ||
        guards_preserved != 1600u || full_frames != 1u) {
        return fail("frozen coverage tally mismatch");
    }

    // Rejections must leave a live counter array and the source untouched.
    const std::uint32_t source_values[] = {0u, 7u, 0x80000000u, 0u};
    const std::uint32_t source_before[4] = {
        source_values[0], source_values[1], source_values[2], source_values[3],
    };
    std::uint32_t counts_values[] = {10u, 0xffffffffu};
    const std::uint32_t counts_before[2] = {10u, 0xffffffffu};
    std::size_t invalid_contracts = 0;
    if (!vibra::portable::accumulate_nonzero_rows_u32(
            nullptr, 2, 2, counts_values) &&
        std::equal(counts_values, counts_values + 2, counts_before)) {
        ++invalid_contracts;
    }
    if (!vibra::portable::accumulate_nonzero_rows_u32(
            source_values, 2, 2, nullptr) &&
        std::equal(source_values, source_values + 4, source_before)) {
        ++invalid_contracts;
    }
    if (!vibra::portable::accumulate_nonzero_rows_u32(
            nullptr, 2, 2, nullptr)) {
        ++invalid_contracts;
    }
    if (invalid_contracts != 3u) return fail("positive-dimension null rejection contract failed");

    std::size_t null_no_work = 0;
    if (vibra::portable::accumulate_nonzero_rows_u32(
            nullptr, std::numeric_limits<std::int32_t>::max(), 0, nullptr)) {
        ++null_no_work;
    }
    if (vibra::portable::accumulate_nonzero_rows_u32(
            nullptr, 0, std::numeric_limits<std::int32_t>::max(), nullptr)) {
        ++null_no_work;
    }
    if (nonpositive_cases != 6u || null_no_work != 2u) {
        return fail("nonpositive null no-work contract failed");
    }

    std::cout << "PASS upstream_nonzero_rows rows=" << cases
              << " positive_cases=" << positive_cases
              << " nonpositive_cases=" << nonpositive_cases
              << " overlapping_cases=" << overlapping_cases
              << " disjoint_cases=" << disjoint_cases
              << " exact_output_words=" << exact_words
              << " changed_words=" << changed_words
              << " guards_preserved=" << guards_preserved
              << " full_frames=" << full_frames
              << " invalid_contracts=" << invalid_contracts << "/3"
              << " nonpositive_contracts=" << nonpositive_cases << "/6"
              << " extra_null_no_work=" << null_no_work << "/2"
              << " all_exact=true\n";
    return 0;
}
