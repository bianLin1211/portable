#include "vibra/frame.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

using vibra::portable::widen_mono8_to_f32;

static int fail(const std::string& message) {
    std::cerr << "FAIL upstream widen: " << message << "\n";
    return 1;
}

static bool unhex(const std::string& hex, std::vector<std::uint8_t>& out) {
    if ((hex.size() & 1u) != 0) return false;
    out.clear();
    out.reserve(hex.size() / 2);
    auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        return -1;
    };
    for (std::size_t i = 0; i < hex.size(); i += 2) {
        const int hi = nibble(hex[i]);
        const int lo = nibble(hex[i + 1]);
        if (hi < 0 || lo < 0) return false;
        out.push_back(static_cast<std::uint8_t>((hi << 4) | lo));
    }
    return true;
}

static std::vector<std::string> fields(const std::string& line) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (true) {
        const std::size_t tab = line.find('\t', start);
        if (tab == std::string::npos) {
            out.push_back(line.substr(start));
            return out;
        }
        out.push_back(line.substr(start, tab - start));
        start = tab + 1;
    }
}

int main(int argc, char** argv) {
    if (argc != 2) return fail("usage: validate_upstream_widen TESTDATA_DIR");
    const std::string path =
        std::string(argv[1]) + "/native_upstream_widen_vectors.tsv";
    std::ifstream input(path, std::ios::binary);
    if (!input) return fail("cannot open frozen native vector table");
    std::string line;
    if (!std::getline(input, line) ||
        line != "count\tinput_hex\tsource_after_hex\toutput_bits_hex") {
        return fail("unexpected table header");
    }

    const float sentinel = -123.25f;
    std::size_t rows = 0, calls = 0, widened_values = 0, guarded_floats = 0;
    bool seen[256] = {};
    std::size_t observed_distinct_values = 0;
    while (std::getline(input, line)) {
        if (line.empty()) return fail("unexpected blank row");
        const auto f = fields(line);
        if (f.size() != 4) return fail("row does not have four fields");
        std::size_t end = 0;
        const unsigned long long parsed = std::stoull(f[0], &end, 10);
        if (f[0].empty() || end != f[0].size() || parsed > 0x7fffffffull) {
            return fail("invalid native count");
        }
        const std::size_t count = static_cast<std::size_t>(parsed);
        if ((count & 3u) != 0) return fail("native row is not dword-aligned");
        std::vector<std::uint8_t> source, source_after, native_bits;
        if (!unhex(f[1], source) || !unhex(f[2], source_after) ||
            !unhex(f[3], native_bits)) {
            return fail("invalid hexadecimal field");
        }
        if (source.size() != count || source_after != source ||
            native_bits.size() != count * 4) {
            return fail("native input, transient source write, or output length differs");
        }
        for (std::uint8_t v : source) {
            seen[v] = true;
        }
        std::uint8_t dummy_source = 0x5au;
        std::vector<float> destination(count + 8, sentinel);
        const std::uint8_t* src = count == 0 ? &dummy_source : source.data();
        std::size_t written = 7;
        if (!widen_mono8_to_f32(src, count, destination.data(), written) ||
            written != count) {
            return fail("valid native-shaped count rejected at " +
                        std::to_string(count));
        }
        if (std::memcmp(destination.data(), native_bits.data(), count * 4) != 0) {
            return fail("binary32 output differs from native at count " +
                        std::to_string(count));
        }
        for (std::size_t i = count; i < destination.size(); ++i) {
            if (std::memcmp(&destination[i], &sentinel, sizeof(float)) != 0) {
                return fail("guard overwritten at count " + std::to_string(count));
            }
            ++guarded_floats;
        }
        ++rows;
        ++calls;
        widened_values += count;
    }
    if (!input.eof()) return fail("failed while reading vector table");
    for (bool value : seen) {
        if (value) ++observed_distinct_values;
    }
    if (rows != 9 || calls != 9 || widened_values != 307592 ||
        guarded_floats != 72 || observed_distinct_values != 256) {
        return fail("native coverage or preservation totals differ");
    }

    const std::size_t unsupported[] = {
        1, 2, 3, 5, 6, 7, 13, 255, 307201, std::size_t{2147483648ull}};
    std::uint8_t source[32] = {};
    float destination[16];
    std::fill(std::begin(destination), std::end(destination), sentinel);
    for (std::size_t count : unsupported) {
        std::size_t written = 9;
        if (widen_mono8_to_f32(source, count, destination, written) ||
            written != 0 ||
            !std::all_of(std::begin(destination), std::end(destination),
                         [sentinel](float v) {
                             return std::memcmp(&v, &sentinel, sizeof(float)) == 0;
                         })) {
            return fail("unsupported count was not rejected cleanly");
        }
    }
    std::size_t written = 9;
    const bool null_ok =
        widen_mono8_to_f32(nullptr, 4, destination, written) ||
        written != 0 ||
        widen_mono8_to_f32(source, 4, nullptr, written) ||
        written != 0 ||
        widen_mono8_to_f32(nullptr, 0, destination, written) ||
        written != 0 ||
        widen_mono8_to_f32(source, 0, nullptr, written) ||
        written != 0;
    if (null_ok ||
        !std::all_of(std::begin(destination), std::end(destination),
                     [sentinel](float v) {
                         return std::memcmp(&v, &sentinel, sizeof(float)) == 0;
                     })) {
        return fail("null pointer contract did not fail closed");
    }

    std::cout << "PASS upstream_widen rows=" << rows << " native_calls=" << calls
              << " exact_float_bits=" << widened_values
              << " exact_output_bytes=" << widened_values * 4
              << " source_bytes_unchanged=" << widened_values
              << " guarded_floats=" << guarded_floats
              << " distinct_byte_values=" << observed_distinct_values
              << " unsupported_counts_rejected=10/10 null_contracts=4/4 all_exact=true\n";
    return 0;
}
