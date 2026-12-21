#include "vibra/frame.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

using vibra::portable::accumulate_nonnegative_i16_histogram256;
using vibra::portable::narrow_f32_to_u16_low16;
using vibra::portable::round_f32_to_i32_nearest_even;

static int fail(const std::string& message) {
    std::cerr << "FAIL upstream numeric: " << message << "\n";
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

static std::uint32_t le32(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) |
           (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[3]) << 24);
}

static std::uint16_t le16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>(p[0] |
                                      (static_cast<std::uint16_t>(p[1]) << 8));
}

static std::uint32_t bits_of(float value) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, 4);
    return bits;
}

static std::uint32_t bits_of(std::int32_t value) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, 4);
    return bits;
}

static std::size_t expected_count(const std::string& name) {
    if (name == "round_0") return 0;
    if (name == "round_1") return 16;
    if (name == "round_2") return 24;
    if (name == "round_3" || name == "round_4" || name == "round_5")
        return 64;
    if (name == "hist_empty") return 0;
    if (name == "hist_basic") return 12;
    if (name == "hist_accumulate_wrap") return 13;
    if (name == "hist_exhaustive_nonnegative_i16") return 32768;
    return std::numeric_limits<std::size_t>::max();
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

int main(int argc, char** argv) {
    if (argc != 2) return fail("usage: validate_upstream_numeric TESTDATA_DIR");
    const std::string path =
        std::string(argv[1]) + "/native_upstream_numeric_vectors.tsv";
    std::ifstream input(path, std::ios::binary);
    if (!input) return fail("cannot open frozen native vector table");
    std::string line;
    if (!std::getline(input, line) ||
        line != "case\toperation\tcount\tinput_hex\tinitial_hex\toutput_hex")
        return fail("bad table header");
    std::size_t rows = 0, round_calls = 0, hist_calls = 0;
    std::size_t integer_values = 0, hist_samples = 0, hist_words = 0;
    std::size_t round_guards = 0, hist_guards = 0, tie_cases = 0;
    std::size_t changed_bins = 0;
    bool zero_length = false;
    while (std::getline(input, line)) {
        if (line.empty()) continue;
        const auto f = split_tabs(line);
        if (f.size() != 6) return fail("bad field count");
        const std::string& name = f[0];
        const std::string& op = f[1];
        const std::size_t count = expected_count(name);
        if (count == std::numeric_limits<std::size_t>::max() ||
            f[2] != std::to_string(count))
            return fail("unexpected case or count");
        std::vector<std::uint8_t> in_bytes, out_bytes, init_bytes;
        if (!unhex(f[3], in_bytes) || !unhex(f[5], out_bytes))
            return fail("bad input/output hex");
        if (op == "round") {
            if (in_bytes.size() != count * 4 || out_bytes.size() != count * 4 ||
                f[4] != "-")
                return fail("bad round vector shape");
            std::vector<float> source(std::max<std::size_t>(count, 1));
            std::vector<std::int32_t> output(count + 8);
            for (std::size_t i = 0; i < count; ++i) {
                const std::uint32_t bits = le32(in_bytes.data() + i * 4);
                float value = 0.0f;
                std::memcpy(&value, &bits, 4);
                source[i] = value;
            }
            const std::vector<float> source_before = source;
            for (auto& word : output) word = static_cast<std::int32_t>(0xA5A5A55Au);
            std::size_t written = 99;
            if (!round_f32_to_i32_nearest_even(source.data(), count,
                                                output.data(), written) ||
                written != count)
                return fail(name + ": round reported failure");
            for (std::size_t i = 0; i < count; ++i) {
                if (bits_of(output[i]) != le32(out_bytes.data() + i * 4))
                    return fail(name + ": native int32 bit mismatch at " +
                                std::to_string(i));
            }
            for (std::size_t i = 0; i < 8; ++i) {
                if (bits_of(output[count + i]) != 0xA5A5A55Au)
                    return fail(name + ": output guard changed");
                ++round_guards;
            }
            for (std::size_t i = 0; i < source.size(); ++i)
                if (bits_of(source[i]) != bits_of(source_before[i]))
                    return fail(name + ": source changed");
            // These are the explicit halfway values in round_1.
            if (name == "round_1") {
                const std::uint32_t ties[] = {
                    0x3f000000u, 0xbf000000u, 0x3fc00000u, 0xbfc00000u,
                    0x40200000u, 0xc0200000u, 0x40600000u, 0xc0600000u,
                    0x40900000u, 0xc0900000u};
                for (std::uint32_t b : ties) {
                    for (std::size_t i = 0; i < count; ++i)
                        if (le32(in_bytes.data() + i * 4) == b) ++tie_cases;
                }
            }
            ++rows;
            ++round_calls;
            integer_values += count;
        } else if (op == "hist") {
            if (in_bytes.size() != count * 2 || !unhex(f[4], init_bytes) ||
                init_bytes.size() != 1024 || out_bytes.size() != 1024)
                return fail("bad hist vector shape");
            std::vector<std::int16_t> samples(std::max<std::size_t>(count, 1));
            for (std::size_t i = 0; i < count; ++i)
                samples[i] = static_cast<std::int16_t>(le16(in_bytes.data() + i * 2));
            const std::vector<std::int16_t> samples_before = samples;
            std::vector<std::uint32_t> hist(256 + 8, 0xDEADBEEFu);
            for (std::size_t i = 0; i < 256; ++i)
                hist[i] = le32(init_bytes.data() + i * 4);
            const std::vector<std::uint32_t> hist_before = hist;
            std::size_t counted = 99;
            if (!accumulate_nonnegative_i16_histogram256(
                    samples.data(), count, hist.data(), counted) ||
                counted != count)
                return fail(name + ": hist reported failure");
            for (std::size_t i = 0; i < 256; ++i) {
                if (hist[i] != le32(out_bytes.data() + i * 4))
                    return fail(name + ": native hist value mismatch at " +
                                std::to_string(i));
                if (hist[i] != hist_before[i]) ++changed_bins;
            }
            for (std::size_t i = 0; i < 8; ++i) {
                if (hist[256 + i] != 0xDEADBEEFu)
                    return fail(name + ": hist guard changed");
                ++hist_guards;
            }
            for (std::size_t i = 0; i < samples.size(); ++i)
                if (samples[i] != samples_before[i])
                    return fail(name + ": samples changed");
            ++rows;
            ++hist_calls;
            hist_samples += count;
            hist_words += 256;
        } else {
            return fail("unknown operation");
        }
        zero_length = zero_length || count == 0;
    }
    if (rows != 10 || round_calls != 6 || hist_calls != 4 || !zero_length)
        return fail("missing native cases");

    // Additional public contract checks; these do not claim native gold.
    const float one = 1.0f;
    std::int32_t guarded = static_cast<std::int32_t>(0x13579bdfu);
    std::size_t written = 77;
    if (round_f32_to_i32_nearest_even(nullptr, 8, &guarded, written) || written != 0 ||
        bits_of(guarded) != 0x13579bdfu)
        return fail("round null source contract");
    written = 77;
    if (round_f32_to_i32_nearest_even(&one, 8, nullptr, written) || written != 0)
        return fail("round null output contract");
    for (std::size_t bad : {std::size_t{0}, std::size_t{1}, std::size_t{7},
                            std::size_t{9}, std::size_t{15}}) {
        if (bad == 0) continue;  // zero is a valid count for non-null buffers.
        written = 77;
        if (round_f32_to_i32_nearest_even(&one, bad, &guarded, written) ||
            written != 0 || bits_of(guarded) != 0x13579bdfu)
            return fail("round misaligned count contract");
    }
    for (std::size_t bad : {std::size_t{1} << 31,
                            std::numeric_limits<std::size_t>::max()}) {
        written = 77;
        if (round_f32_to_i32_nearest_even(&one, bad, &guarded, written) ||
            written != 0 || bits_of(guarded) != 0x13579bdfu)
            return fail("round excessive count contract");
    }

    const std::int16_t good_samples[] = {1, 2, -1, 255};
    const std::int16_t one_sample = 1;
    std::vector<std::uint32_t> guard_hist(264, 0xCAFEBABEu);
    const auto guard_before = guard_hist;
    std::size_t counted = 77;
    if (accumulate_nonnegative_i16_histogram256(nullptr, 1, guard_hist.data(),
                                                counted) || counted != 0 ||
        guard_hist != guard_before)
        return fail("hist null samples contract");
    counted = 77;
    if (accumulate_nonnegative_i16_histogram256(&one_sample, 1, nullptr, counted) ||
        counted != 0)
        return fail("hist null histogram contract");
    counted = 77;
    if (accumulate_nonnegative_i16_histogram256(
            good_samples, 4, guard_hist.data(), counted) || counted != 0 ||
        guard_hist != guard_before)
        return fail("hist negative sample must be rejected atomically");
    counted = 77;
    if (accumulate_nonnegative_i16_histogram256(
            &one_sample, std::size_t{1} << 31, guard_hist.data(), counted) ||
        counted != 0 || guard_hist != guard_before)
        return fail("hist excessive count contract");
    counted = 77;
    if (accumulate_nonnegative_i16_histogram256(
            nullptr, 0, guard_hist.data(), counted) || counted != 0 ||
        guard_hist != guard_before)
        return fail("hist zero-count null contract");
    // The new full-width conversion and the existing low-word narrowing must
    // agree on their low 16 bits for the complete directly observed tie set.
    const float observed[] = {0.5f, -0.5f, 1.5f, -1.5f, 2.5f,
                              -2.5f, 3.5f, -3.5f};
    std::int32_t full[8];
    std::uint16_t low[8];
    std::size_t full_n = 0, low_n = 0;
    if (!round_f32_to_i32_nearest_even(observed, 8, full, full_n) ||
        !narrow_f32_to_u16_low16(observed, 8, low, low_n))
        return fail("cross-check call failed");
    for (std::size_t i = 0; i < 8; ++i)
        if ((bits_of(full[i]) & 0xffffu) != low[i])
            return fail("full-width / low16 cross-check mismatch");

    std::cout << "PASS upstream_numeric native_rows=" << rows
              << " round_calls=" << round_calls
              << " exact_i32_values=" << integer_values
              << " hist_calls=" << hist_calls
              << " hist_samples_checked=" << hist_samples
              << " exact_hist_words=" << hist_words
              << " round_guards_preserved=" << round_guards
              << " hist_guards_preserved=" << hist_guards
              << " nonzero_bins_changed=" << changed_bins
              << " tie_occurrences=" << tie_cases
              << " round_invalid_contracts=8/8 hist_invalid_contracts=5/5"
              << " low16_crosscheck=8/8 all_exact=true\n";
    return 0;
}
