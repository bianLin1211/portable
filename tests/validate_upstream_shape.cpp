#include <vibra/shape_response.hpp>

#include <algorithm>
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

constexpr std::int32_t kSentinel = static_cast<std::int32_t>(0xA5A5A55Au);
constexpr std::size_t kGuardWords = 8;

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

int nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool decode_hex(const std::string& text, std::size_t expected_bytes,
                std::vector<std::uint8_t>& output) {
    if (text.size() != expected_bytes * 2) return false;
    output.resize(expected_bytes);
    for (std::size_t i = 0; i < expected_bytes; ++i) {
        const int hi = nibble(text[i * 2]);
        const int lo = nibble(text[i * 2 + 1]);
        if (hi < 0 || lo < 0) return false;
        output[i] = static_cast<std::uint8_t>((hi << 4) | lo);
    }
    return true;
}

std::int32_t load_i32_le(const std::vector<std::uint8_t>& bytes,
                         std::size_t index) {
    const std::uint32_t bits =
        static_cast<std::uint32_t>(bytes[index * 4]) |
        (static_cast<std::uint32_t>(bytes[index * 4 + 1]) << 8) |
        (static_cast<std::uint32_t>(bytes[index * 4 + 2]) << 16) |
        (static_cast<std::uint32_t>(bytes[index * 4 + 3]) << 24);
    std::int32_t result;
    std::memcpy(&result, &bits, sizeof(result));
    return result;
}

template <typename T>
bool parse_decimal(const std::string& text, T& value) {
    if (text.empty()) return false;
    const char* first = text.data();
    const char* last = first + text.size();
    const auto result = std::from_chars(first, last, value);
    return result.ec == std::errc{} && result.ptr == last;
}

bool is_sentinel(std::uint32_t bits) {
    return bits == static_cast<std::uint32_t>(kSentinel);
}

struct Tally {
    std::size_t rows = 0;
    std::size_t scalar_rows = 0;
    std::size_t table_rows = 0;
    std::size_t scalar_calls = 0;
    std::size_t table_calls = 0;
    std::size_t table_values = 0;
    std::size_t crosschecks = 0;
    std::size_t guards = 0;
    std::size_t nonzero_flags = 0;
    std::size_t multibit_flags = 0;
};

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: validate_upstream_shape VECTORS.tsv\n";
        return 64;
    }
    const std::string supplied = argv[1];
    std::ifstream input(supplied, std::ios::binary);
    std::string line;
    bool have_header = input && static_cast<bool>(std::getline(input, line));
    if (!have_header) {
        // On Linux an ifstream may open a directory yet yield no header.
        // Fall back on either an open failure or an empty initial read.
        input.close();
        input.clear();
        input.open(supplied + "/native_upstream_shape_vectors.tsv",
                   std::ios::binary);
        have_header = input && static_cast<bool>(std::getline(input, line));
    }
    if (!input) {
        std::cerr << "FAIL upstream_shape cannot open " << supplied << '\n';
        return 2;
    }
    if (!have_header) {
        std::cerr << "FAIL upstream_shape missing header\n";
        return 1;
    }
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line != "case\toperation\tmode\tflag\tcount\tinput_hex\toutput_hex\tguard_hex") {
        std::cerr << "FAIL upstream_shape unexpected header\n";
        return 1;
    }
    Tally tally;
    std::unordered_set<std::string> names;
    std::size_t line_number = 1;
    while (std::getline(input, line)) {
        ++line_number;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::vector<std::string> fields = split_tabs(line);
        auto fail = [&](const char* message) {
            std::cerr << "FAIL upstream_shape line=" << line_number
                      << ": " << message << '\n';
            return 1;
        };
        if (fields.size() != 8) return fail("expected eight columns");
        const std::string& name = fields[0];
        if (name.empty() || !names.insert(name).second) return fail("bad case name");
        std::int32_t mode = 0;
        std::size_t count = 0;
        if (!parse_decimal(fields[2], mode) || !parse_decimal(fields[4], count))
            return fail("bad decimal mode/count");
        if (fields[1] == "scalar") {
            if (fields[3] != "-" || fields[7] != "-" || count == 0)
                return fail("bad scalar layout");
            std::vector<std::uint8_t> native_input;
            std::vector<std::uint8_t> native_output;
            if (!decode_hex(fields[5], count * 4, native_input) ||
                !decode_hex(fields[6], count * 4, native_output))
                return fail("bad scalar hex");
            for (std::size_t i = 0; i < count; ++i) {
                const std::int32_t x = load_i32_le(native_input, i);
                const std::int32_t expected = load_i32_le(native_output, i);
                const std::int32_t actual =
                    vibra::shape_response_value(x, mode);
                if (actual != expected) {
                    std::cerr << "FAIL upstream_shape line=" << line_number
                              << " scalar i=" << i << " mode=" << mode
                              << " input=" << x << " expected=" << expected
                              << " actual=" << actual << '\n';
                    return 1;
                }
            }
            ++tally.scalar_rows;
            tally.scalar_calls += count;
        } else if (fields[1] == "table") {
            unsigned int flag = 0;
            if (!parse_decimal(fields[3], flag) || flag > 255u ||
                fields[5] != "-")
                return fail("bad table flag/input");
            std::vector<std::uint8_t> native_output;
            std::vector<std::uint8_t> native_guard;
            if (!decode_hex(fields[6], count * 4, native_output) ||
                !decode_hex(fields[7], kGuardWords * 4, native_guard))
                return fail("bad table output/guard hex");
            for (std::size_t i = 0; i < kGuardWords; ++i) {
                const std::uint32_t bits = static_cast<std::uint32_t>(
                    native_guard[i * 4]) |
                    (static_cast<std::uint32_t>(native_guard[i * 4 + 1]) << 8) |
                    (static_cast<std::uint32_t>(native_guard[i * 4 + 2]) << 16) |
                    (static_cast<std::uint32_t>(native_guard[i * 4 + 3]) << 24);
                if (!is_sentinel(bits))
                    return fail("native guard was not the documented sentinel");
            }
            std::vector<std::int32_t> actual(count + kGuardWords, kSentinel);
            const bool centered = flag != 0u;
            const bool ok = vibra::fill_shape_response(
                actual.data(), count, mode, centered);
            if (!ok) return fail("valid table call rejected");
            const std::int32_t center = -static_cast<std::int32_t>(count / 2);
            for (std::size_t i = 0; i < count; ++i) {
                const std::int32_t expected = load_i32_le(native_output, i);
                const std::int32_t x = centered ? std::abs(center + static_cast<std::int32_t>(i))
                                                : static_cast<std::int32_t>(i);
                if (vibra::shape_response_value(x, mode) != expected)
                    return fail("native table disagrees with scalar profile");
                if (actual[i] != expected) {
                    std::cerr << "FAIL upstream_shape line=" << line_number
                              << " table i=" << i << " mode=" << mode
                              << " flag=" << flag << " expected=" << expected
                              << " actual=" << actual[i] << '\n';
                    return 1;
                }
            }
            for (std::size_t i = 0; i < kGuardWords; ++i) {
                if (actual[count + i] != kSentinel)
                    return fail("portable table overwrote its sentinel");
            }
            ++tally.table_rows;
            ++tally.table_calls;
            tally.table_values += count;
            tally.crosschecks += count;
            tally.guards += kGuardWords;
            if (flag != 0u) ++tally.nonzero_flags;
            if (flag != 0u && flag != 1u) ++tally.multibit_flags;
        } else {
            return fail("unknown operation");
        }
        ++tally.rows;
    }
    if (tally.rows != 1046 || tally.scalar_rows != 18 ||
        tally.table_rows != 1028 || tally.scalar_calls != 197988 ||
        tally.table_calls != 1028 || tally.table_values != 152832 ||
        tally.crosschecks != 152832 || tally.guards != 8224 ||
        tally.nonzero_flags != 578 || tally.multibit_flags != 128) {
        std::cerr << "FAIL upstream_shape unexpected vector totals\n";
        return 1;
    }

    // Portable contract checks not attributed to a native call.
    std::vector<std::int32_t> untouched(16, kSentinel);
    if (!vibra::fill_shape_response(untouched.data(), 0, 1, true) ||
        vibra::fill_shape_response(static_cast<std::int32_t*>(nullptr), 0, 1, false) ||
        vibra::fill_shape_response(static_cast<std::int32_t*>(nullptr), 1, 1, true)) {
        std::cerr << "FAIL upstream_shape null/empty contract\n";
        return 1;
    }
    const std::size_t too_large[] = {
        static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) + 1u,
        std::numeric_limits<std::size_t>::max()};
    for (std::size_t count : too_large) {
        if (vibra::fill_shape_response(untouched.data(), count, 1, false)) {
            std::cerr << "FAIL upstream_shape oversized count accepted\n";
            return 1;
        }
    }
    for (std::int32_t value : untouched) {
        if (value != kSentinel) {
            std::cerr << "FAIL upstream_shape output changed on rejected call\n";
            return 1;
        }
    }
    std::cout << "PASS upstream_shape rows=" << tally.rows
              << " scalar_rows=" << tally.scalar_rows
              << " table_rows=" << tally.table_rows
              << " scalar_calls=" << tally.scalar_calls
              << " table_calls=" << tally.table_calls
              << " exact_scalar_values=" << tally.scalar_calls
              << " exact_table_values=" << tally.table_values
              << " table_scalar_crosschecks=" << tally.crosschecks
              << " guard_words_preserved=" << tally.guards
              << " nonzero_flag_calls=" << tally.nonzero_flags
              << " multibit_flag_calls=" << tally.multibit_flags
              << " invalid_table_contracts=4/4 all_exact=true\n";
    return 0;
}
