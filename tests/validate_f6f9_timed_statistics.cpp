#include "vibra/f6f9_timed_statistics.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace {

using vibra::portable::F6F9TimeWindows;
using vibra::portable::F6F9TimedSample;
using vibra::portable::F6F9TimedStatisticsResult;

uint32_t bits(float value) {
    uint32_t word = 0;
    std::memcpy(&word, &value, sizeof word);
    return word;
}

float from_bits(uint32_t word) {
    float value = 0.0f;
    std::memcpy(&value, &word, sizeof value);
    return value;
}

std::array<uint32_t, 18> flattened(const F6F9TimedStatisticsResult& result) {
    return {
        bits(result.m.f6.m), bits(result.m.f6.s), bits(result.m.f6.vi),
        bits(result.m.f9.m), bits(result.m.f9.s), bits(result.m.f9.vi),
        bits(result.m1.f6.m), bits(result.m1.f6.s), bits(result.m1.f6.vi),
        bits(result.m1.f9.m), bits(result.m1.f9.s), bits(result.m1.f9.vi),
        bits(result.m2.f6.m), bits(result.m2.f6.s), bits(result.m2.f6.vi),
        bits(result.m2.f9.m), bits(result.m2.f9.s), bits(result.m2.f9.vi)};
}

// Values are well separated from the expected results, so partial writes or
// aliasing the input sequence as an output are visible.
F6F9TimedStatisticsResult sentinel() {
    F6F9TimedStatisticsResult result;
    result.m.f6 = {-101.0f, -102.0f, -103.0f};
    result.m.f9 = {-104.0f, -105.0f, -106.0f};
    result.m1.f6 = {-107.0f, -108.0f, -109.0f};
    result.m1.f9 = {-110.0f, -111.0f, -112.0f};
    result.m2.f6 = {-113.0f, -114.0f, -115.0f};
    result.m2.f9 = {-116.0f, -117.0f, -118.0f};
    return result;
}

int fail(const char* label) {
    std::cerr << "FAIL f6f9_timed_statistics: " << label << "\n";
    return 1;
}

int self_test() {
    // begin is excluded and end is included. F6 has six samples in M, two
    // in M1 and four in M2; F9 independently has eight, three and five.
    // Boundary values 99 are deliberately outliers that would alter the bits
    // if either open/closed boundary were implemented incorrectly.
    const std::vector<F6F9TimedSample> f6 = {
        {0.0, 99.0f}, {1.0, 1.0f}, {2.0, 2.0f}, {2.5, 3.0f},
        {3.0, 4.0f}, {3.5, 5.0f}, {4.0, 6.0f}, {4.1, 99.0f}};
    // Two samples share the split timestamp: both belong to M1, neither to M2.
    // Equal timestamps in nondecreasing order are valid input.
    const std::vector<F6F9TimedSample> f9 = {
        {1.2, 2.0f}, {2.0, 4.0f}, {2.0, 4.0f}, {2.1, 6.0f},
        {2.5, 8.0f}, {3.0, 10.0f}, {3.5, 12.0f}, {4.0, 14.0f}};
    const F6F9TimeWindows windows{0.0, 2.0, 4.0};
    F6F9TimedStatisticsResult result;
    if (!aggregate_timestamped_f6f9(f6.data(), f6.size(), f9.data(), f9.size(),
                                    windows, result)) {
        return fail("rejected valid deliberately uneven streams");
    }
    // Independently computed IEEE-754 binary32 bit patterns from the stated
    // rule. Order: M, M1, M2; for each group F6 then F9; within each triple
    // M, S, Vi. Medians are 3.5/1.5/4.5 for F6; only their expected bits are
    // asserted here. Population sigma uses ddof=0. Under R81's observed F9
    // saturation, this fixture's F6 sigma values all exceed 0.1, so F9.M is
    // the binary32 ceiling 1 and F9.Vi equals the independently computed F9.S.
    const std::array<uint32_t, 18> expected = {
        0x40600000u, 0x3fda9a04u, 0x3ef9d497u,
        0x3f800000u, 0x407dfdfcu, 0x407dfdfcu,
        0x3fc00000u, 0x3f000000u, 0x3eaaaaabu,
        0x3f800000u, 0x3f715befu, 0x3f715befu,
        0x40900000u, 0x3f8f1bbdu, 0x3e7e6a34u,
        0x3f800000u, 0x403504f3u, 0x403504f3u};
    if (flattened(result) != expected) {
        return fail("binary32 vectors or window membership differ");
    }

    // Exercise the odd-median branch in both halves. Input value order is not
    // sorted; the leaf must select the middle by value, not by arrival order.
    const std::vector<F6F9TimedSample> odd_f6 = {
        {1.0, 100.0f}, {2.0, 1.0f}, {3.0, 3.0f},
        {4.0, 1.0f}, {5.0, 5.0f}, {6.0, 7.0f}};
    const std::vector<F6F9TimedSample> steady_f9 = {
        {1.0, 2.0f}, {2.0, 2.0f}, {3.0, 2.0f},
        {4.0, 2.0f}, {5.0, 2.0f}, {6.0, 2.0f}};
    F6F9TimedStatisticsResult odd;
    if (!aggregate_timestamped_f6f9(odd_f6.data(), odd_f6.size(),
                                    steady_f9.data(), steady_f9.size(),
                                    {0.0, 3.0, 6.0}, odd)) {
        return fail("rejected valid odd-count halves");
    }
    if (bits(odd.m.f6.m) != 0x40800000u ||
        bits(odd.m1.f6.m) != 0x40400000u ||
        bits(odd.m2.f6.m) != 0x40a00000u ||
        bits(odd.m.f9.s) != 0u || bits(odd.m.f9.vi) != 0u) {
        return fail("odd-count median or zero dispersion relation");
    }
    for (const auto& group : {odd.m, odd.m1, odd.m2}) {
        const float scaled = 10.0f * group.f6.s;
        const float expected_f9m = scaled < 1.0f ? scaled : 1.0f;
        if (bits(group.f9.m) != bits(expected_f9m)) {
            return fail("F9.M differs from binary32 ten-times F6.S capped at one");
        }
    }

    // R81 special-branch saturation: 1/9 alternating samples give F6 sigma 4,
    // so 10*sigma is 40 and F9.M must be binary32 1 in each timestamp group.
    std::vector<F6F9TimedSample> saturating;
    for (int i = 0; i < 12; ++i) saturating.push_back({static_cast<double>(i + 1), i % 2 == 0 ? 1.0f : 9.0f});
    F6F9TimedStatisticsResult saturated;
    if (!aggregate_timestamped_f6f9(saturating.data(), saturating.size(), steady_f9.data(), steady_f9.size(),
                                    {0.0, 4.0, 12.0}, saturated)) {
        return fail("rejected valid saturation vector");
    }
    for (const auto& group : {saturated.m, saturated.m1, saturated.m2}) {
        if (bits(group.f6.s) != 0x40800000u || bits(group.f9.m) != 0x3f800000u) {
            return fail("R81 F9.M minss saturation differs in a timestamp group");
        }
    }

    const auto rejects = [&](const char* label, const auto& a, std::size_t na,
                             const auto& b, std::size_t nb,
                             const F6F9TimeWindows& w) {
        F6F9TimedStatisticsResult held = sentinel();
        const F6F9TimedStatisticsResult before = held;
        const bool accepted = aggregate_timestamped_f6f9(
            na == 0 ? nullptr : a.data(), na, nb == 0 ? nullptr : b.data(), nb,
            w, held);
        if (accepted) {
            std::cerr << "FAIL f6f9_timed_statistics: accepted " << label << "\n";
            return 1;
        }
        if (flattened(held) != flattened(before)) {
            std::cerr << "FAIL f6f9_timed_statistics: changed output on "
                      << label << "\n";
            return 1;
        }
        return 0;
    };

#define REJECT(...) \
    if (rejects(__VA_ARGS__) != 0) return 1

    REJECT("null F6", f6, 0, f9, f9.size(), windows);
    {
        F6F9TimedStatisticsResult held = sentinel();
        const auto before = flattened(held);
        if (aggregate_timestamped_f6f9(nullptr, 1, f9.data(), f9.size(),
                                       windows, held) ||
            aggregate_timestamped_f6f9(f6.data(), f6.size(), nullptr, 1,
                                       windows, held) ||
            flattened(held) != before) {
            return fail("null typed stream or output unchanged");
        }
    }
    REJECT("empty F9", f6, f6.size(), f9, 0, windows);
    {
        auto bad = f6;
        bad[3].time_seconds = 0.5;
        REJECT("decreasing F6 timestamp", bad, bad.size(), f9, f9.size(), windows);
    }
    {
        auto bad = f9;
        bad[2].time_seconds = std::numeric_limits<double>::quiet_NaN();
        REJECT("NaN timestamp", f6, f6.size(), bad, bad.size(), windows);
    }
    {
        auto bad = f6;
        bad[1].value = 0.0f;
        REJECT("zero F6", bad, bad.size(), f9, f9.size(), windows);
    }
    {
        auto bad = f9;
        bad[1].value = -4.0f;
        REJECT("negative F9", f6, f6.size(), bad, bad.size(), windows);
    }
    {
        auto bad = f6;
        bad[2].value = std::numeric_limits<float>::quiet_NaN();
        REJECT("NaN F6", bad, bad.size(), f9, f9.size(), windows);
    }
    {
        auto bad = f9;
        bad[2].value = std::numeric_limits<float>::infinity();
        REJECT("infinite F9", f6, f6.size(), bad, bad.size(), windows);
    }
    {
        auto bad = f9;
        bad[2].value = std::numeric_limits<float>::denorm_min();
        // Tiny positive values are not rejected by an arbitrary epsilon.
        F6F9TimedStatisticsResult tiny;
        if (!aggregate_timestamped_f6f9(f6.data(), f6.size(), bad.data(), bad.size(),
                                        windows, tiny)) {
            return fail("positive subnormal raw value rejected");
        }
    }
    REJECT("begin equals split", f6, f6.size(), f9, f9.size(), {2.0, 2.0, 4.0});
    REJECT("split equals end", f6, f6.size(), f9, f9.size(), {0.0, 4.0, 4.0});
    REJECT("reversed split and end", f6, f6.size(), f9, f9.size(),
           {0.0, 4.5, 4.0});
    REJECT("NaN window", f6, f6.size(), f9, f9.size(),
           {0.0, std::numeric_limits<double>::quiet_NaN(), 4.0});
    REJECT("infinite end", f6, f6.size(), f9, f9.size(),
           {0.0, 2.0, std::numeric_limits<double>::infinity()});
    REJECT("empty M", f6, f6.size(), f9, f9.size(), {10.0, 11.0, 12.0});
    REJECT("empty M1", f6, f6.size(), f9, f9.size(), {0.0, 0.5, 4.0});
    REJECT("empty M2", f6, f6.size(), f9, f9.size(), {0.0, 4.0, 5.0});
    REJECT("F9 empty only in M2 while F6 has M2", f6, f6.size(), f9, 3,
           windows);
#undef REJECT
    std::cout << "PASS f6f9_timed_statistics\n";
    return 0;
}

bool read_stream(std::size_t count, std::vector<F6F9TimedSample>& samples) {
    samples.resize(count);
    for (std::size_t i = 0; i < count; ++i) {
        double time = 0.0;
        uint32_t word = 0;
        if (!(std::cin >> std::dec >> time >> std::hex >> word)) return false;
        samples[i].time_seconds = time;
        samples[i].value = from_bits(word);
    }
    return true;
}

int batch() {
    std::size_t cases = 0;
    if (!(std::cin >> std::dec >> cases) || cases == 0 || cases > 1024) {
        std::cerr << "invalid case count\n";
        return 2;
    }
    std::cout << std::hex << std::nouppercase;
    for (std::size_t c = 0; c < cases; ++c) {
        std::size_t nf6 = 0, nf9 = 0;
        F6F9TimeWindows w;
        if (!(std::cin >> std::dec >> nf6 >> nf9 >> w.begin_seconds >>
              w.split_seconds >> w.end_seconds) ||
            nf6 == 0 || nf9 == 0 || nf6 > 1000000 || nf9 > 1000000) {
            std::cerr << "invalid case header\n";
            return 2;
        }
        std::vector<F6F9TimedSample> f6, f9;
        if (!read_stream(nf6, f6) || !read_stream(nf9, f9)) {
            std::cerr << "truncated case input\n";
            return 2;
        }
        F6F9TimedStatisticsResult result;
        if (!aggregate_timestamped_f6f9(f6.data(), f6.size(), f9.data(), f9.size(),
                                        w, result)) {
            std::cerr << "statistics leaf rejected case " << c << "\n";
            return 2;
        }
        const std::array<uint32_t, 18> values = flattened(result);
        for (const uint32_t value : values) {
            std::cout << value << '\n';
        }
    }
    if (!std::cout.good()) return 2;
    std::cerr << "cases=" << cases << "\n";
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc == 1) return self_test();
    if (argc == 2 && std::string(argv[1]) == "--self-test") return self_test();
    if (argc == 2 && std::string(argv[1]) == "--stdin-timed-bits") return batch();
    std::cerr << "usage: validate_f6f9_timed_statistics "
                 "[--self-test|--stdin-timed-bits]\n";
    return 2;
}
