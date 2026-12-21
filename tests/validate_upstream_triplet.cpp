#include "vibra/frame.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <string>
#include <vector>

using vibra::portable::replicate_mono8_to_bgr24;

static int fail(const std::string& message) {
    std::cerr << "FAIL upstream triplet: " << message << "\n";
    return 1;
}

static bool unhex(const std::string& text, std::vector<std::uint8_t>& bytes) {
    if ((text.size() & 1u) != 0) return false;
    bytes.clear();
    bytes.reserve(text.size() / 2u);
    auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        return -1;
    };
    for (std::size_t i = 0; i < text.size(); i += 2) {
        const int hi = nibble(text[i]);
        const int lo = nibble(text[i + 1]);
        if (hi < 0 || lo < 0) return false;
        bytes.push_back(static_cast<std::uint8_t>((hi << 4) | lo));
    }
    return true;
}

int main(int argc, char** argv) {
    if (argc != 2) return fail("usage: validate_upstream_triplet TESTDATA_DIR");
    const std::string path =
        std::string(argv[1]) + "/native_upstream_triplet_vectors.tsv";
    std::ifstream input(path, std::ios::binary);
    if (!input) return fail("cannot open frozen native vector table");
    std::string line;
    if (!std::getline(input, line) ||
        line != "case\tcount\tinput_mono8_hex\toutput_bgr24_hex") {
        return fail("unexpected table header");
    }

    const std::uint8_t sentinel = 0xa5u;
    const std::vector<std::string> expected_cases = {
        "empty", "single_zero", "single_ff", "edges", "all_byte_values",
        "pattern_1", "pattern_2", "pattern_3", "pattern_7", "pattern_8",
        "pattern_15", "pattern_16", "pattern_17", "pattern_31", "pattern_32",
        "pattern_33", "pattern_63", "pattern_64", "pattern_65", "pattern_127",
        "pattern_128", "pattern_129", "pattern_255", "pattern_256", "pattern_257",
        "pattern_1023", "full_640x480_pattern",
    };
    std::size_t rows = 0, calls = 0, outputs_checked = 0;
    std::size_t source_bytes_checked = 0, guarded_bytes = 0;
    bool seen[256] = {};
    std::size_t distinct_output_values = 0;
    while (std::getline(input, line)) {
        if (line.empty()) return fail("unexpected blank row");
        const std::size_t t0 = line.find('\t');
        const std::size_t t1 = t0 == std::string::npos ? t0 : line.find('\t', t0 + 1);
        const std::size_t t2 = t1 == std::string::npos ? t1 : line.find('\t', t1 + 1);
        if (t2 == std::string::npos || line.find('\t', t2 + 1) != std::string::npos) {
            return fail("row does not have four columns");
        }
        if (rows >= expected_cases.size() || line.substr(0, t0) != expected_cases[rows]) {
            return fail("case identity or ordering differs");
        }
        const std::string count_text = line.substr(t0 + 1, t1 - t0 - 1);
        std::size_t end = 0;
        const unsigned long long parsed = std::stoull(count_text, &end, 10);
        if (count_text.empty() || end != count_text.size() ||
            parsed > 0x7fffffffu || count_text[0] == '+') {
            return fail("invalid native count");
        }
        const std::size_t count = static_cast<std::size_t>(parsed);
        std::vector<std::uint8_t> source, native;
        if (!unhex(line.substr(t1 + 1, t2 - t1 - 1), source) ||
            !unhex(line.substr(t2 + 1), native)) {
            return fail("invalid hexadecimal field");
        }
        if (source.size() != count || native.size() != count * 3u) {
            return fail("native input or output length differs");
        }

        const std::vector<std::uint8_t> before = source;
        std::vector<std::uint8_t> actual(count * 3u + 16u, sentinel);
        std::uint8_t dummy_source[4] = {7u, 7u, 7u, 7u};
        std::uint8_t dummy_output[16];
        std::fill(std::begin(dummy_output), std::end(dummy_output), sentinel);
        const std::uint8_t* const source_ptr = count == 0 ? dummy_source : source.data();
        std::uint8_t* const output_ptr = count == 0 ? dummy_output : actual.data();
        std::size_t written = 9;
        if (!replicate_mono8_to_bgr24(source_ptr, count, output_ptr, written) ||
            written != count * 3u) {
            return fail("valid native-shaped count rejected or wrong write count at case " +
                        expected_cases[rows]);
        }
        if (source != before) return fail("portable helper modified its input");
        if (!native.empty() && std::memcmp(actual.data(), native.data(), count * 3u) != 0) {
            return fail("native output differs at case " + expected_cases[rows]);
        }
        for (std::size_t i = 0; i < count; ++i) {
            for (std::size_t lane = 0; lane < 3; ++lane) {
                if (native[i * 3u + lane] != source[i]) {
                    return fail("native triplet relation differs at case " +
                                expected_cases[rows]);
                }
            }
        }
        auto check_sentinel = [sentinel](std::uint8_t value) { return value == sentinel; };
        if (!std::all_of(actual.begin() + static_cast<std::ptrdiff_t>(count * 3u),
                         actual.end(), check_sentinel) ||
            !std::all_of(std::begin(dummy_output), std::end(dummy_output), check_sentinel)) {
            return fail("guard byte changed at case " + expected_cases[rows]);
        }
        for (std::uint8_t value : native) seen[value] = true;
        guarded_bytes += 16u;
        outputs_checked += native.size();
        source_bytes_checked += source.size();
        ++rows;
        ++calls;
    }
    if (!input.eof()) return fail("failed while reading vector table");
    for (bool present : seen) {
        if (present) ++distinct_output_values;
    }
    if (rows != expected_cases.size() || calls != expected_cases.size() ||
        outputs_checked != 930018u || source_bytes_checked != 310006u ||
        distinct_output_values != 256u) {
        return fail("native coverage totals differ");
    }

    std::uint8_t source[12] = {};
    std::uint8_t destination[64];
    std::fill(std::begin(destination), std::end(destination), sentinel);
    auto unchanged = [&]() {
        return std::all_of(std::begin(destination), std::end(destination),
                           [sentinel](std::uint8_t value) { return value == sentinel; });
    };
    std::size_t written = 7;
    const bool null_ok =
        replicate_mono8_to_bgr24(nullptr, 0, destination, written) ||
        replicate_mono8_to_bgr24(source, 0, nullptr, written) ||
        replicate_mono8_to_bgr24(nullptr, 4, destination, written) ||
        replicate_mono8_to_bgr24(source, 4, nullptr, written) ||
        written != 0 || !unchanged();
    if (null_ok) return fail("null pointer contract did not fail closed");

    const std::size_t unsupported[] = {
        std::size_t{0x80000000u}, std::size_t{0xffffffffu},
        std::numeric_limits<std::size_t>::max(),
        static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) + 1u,
    };
    for (std::size_t count : unsupported) {
        written = 7;
        if (replicate_mono8_to_bgr24(source, count, destination, written) ||
            written != 0 || !unchanged()) {
            return fail("out-of-contract count was not rejected cleanly");
        }
    }

    std::cout << "PASS upstream_triplet rows=" << rows << " native_calls=" << calls
              << " exact_output_bytes=" << outputs_checked
              << " source_bytes_unchanged=" << source_bytes_checked
              << " guarded_bytes=" << guarded_bytes
              << " triplet_bytes_verified=" << outputs_checked
              << " distinct_output_values=" << distinct_output_values
              << " unsupported_counts_rejected=" << std::size(unsupported) << "/"
              << std::size(unsupported) << " null_contracts=4/4 all_exact=true\n";
    return 0;
}
