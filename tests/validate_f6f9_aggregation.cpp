#include "vibra/f6f9_aggregation.hpp"

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace {

using vibra::portable::F6F9AggregationResult;
using vibra::portable::aggregate_observed_f6f9;

int failures = 0;

void check(bool condition, const char* label) {
    if (!condition) {
        std::printf("FAIL %s\n", label);
        ++failures;
    }
}

std::uint32_t bits(float value) {
    std::uint32_t word = 0;
    static_assert(sizeof(word) == sizeof(value), "binary32 bit inspection");
    std::memcpy(&word, &value, sizeof(word));
    return word;
}

float from_bits(std::uint32_t word) {
    float value = 0.0f;
    std::memcpy(&value, &word, sizeof(value));
    return value;
}

template <std::size_t N>
std::array<float, N> unpack(const std::uint32_t (&words)[N]) {
    std::array<float, N> result{};
    for (std::size_t i = 0; i < N; ++i) result[i] = from_bits(words[i]);
    return result;
}

std::array<float, 18> flatten(const F6F9AggregationResult& result) {
    return {result.m.f6.m, result.m.f6.s, result.m.f6.vi,
            result.m.f9.m, result.m.f9.s, result.m.f9.vi,
            result.m1.f6.m, result.m1.f6.s, result.m1.f6.vi,
            result.m1.f9.m, result.m1.f9.s, result.m1.f9.vi,
            result.m2.f6.m, result.m2.f6.s, result.m2.f6.vi,
            result.m2.f9.m, result.m2.f9.s, result.m2.f9.vi};
}

bool equal_result(const F6F9AggregationResult& left,
                  const F6F9AggregationResult& right) {
    const auto a = flatten(left);
    const auto b = flatten(right);
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (bits(a[i]) != bits(b[i])) return false;
    }
    return true;
}

int self_test() {
    // Frozen R54 raw nonzero change-sequence tails. Both captured runs had
    // identical nonzero F6 and F9 change sequences (110 and 109 values).
    const std::uint32_t raw_f6_tail_bits[14] = {
        0x3e3e2a95u, 0x3e442742u, 0x3e457c6fu, 0x3e4ed426u,
        0x3e5df549u, 0x3e571f42u, 0x3e5038d9u, 0x3e484c10u,
        0x3e438dd3u, 0x3e3d0520u, 0x3e3904f1u, 0x3e32fc15u,
        0x3e2d3b9cu, 0x3e29cee4u};
    const std::uint32_t raw_f9_tail_bits[14] = {
        0x3da1b333u, 0x3d5e2f3cu, 0x3d6137f8u, 0x3d4bf5cbu,
        0x3dbc030fu, 0x3dc3c4e4u, 0x3dc3f804u, 0x3dbad6ccu,
        0x3db8bb53u, 0x3dcbf625u, 0x3dd9cf7cu, 0x3df02621u,
        0x3e09efa6u, 0x3e177462u};
    const std::uint32_t expected[18] = {
        0x3e43da8au, 0x3c6a6f31u, 0x3d9936e1u, 0x3e12857fu, 0x3ce165d9u, 0x3e44e7e1u,
        0x3e44d1d8u, 0x3bbf02d4u, 0x3cf871ddu, 0x3d6ec389u, 0x3c3aee67u, 0x3e486cfau,
        0x3e40497au, 0x3c86506bu, 0x3db2d175u, 0x3e27e486u, 0x3c9be3fbu, 0x3dedb309u};
    const auto f6 = unpack(raw_f6_tail_bits);
    const auto f9 = unpack(raw_f9_tail_bits);
    F6F9AggregationResult baseline;
    check(aggregate_observed_f6f9(f6.data(), f6.size(), f9.data(), f9.size(), baseline),
          "frozen tail aggregate succeeds");
    const auto actual = flatten(baseline);
    for (std::size_t i = 0; i < actual.size(); ++i) {
        if (bits(actual[i]) != expected[i]) {
            std::printf("FAIL frozen field %zu: got %08x expected %08x\n", i,
                        static_cast<unsigned>(bits(actual[i])),
                        static_cast<unsigned>(expected[i]));
            ++failures;
        }
    }

    // R77 pins binary32 mean rounding and binary32 centered differences.
    // With this positive vector the old all-binary64 centering produced sigma
    // 0x3b87aa39; the observed arithmetic gives 0x3b87aa3a. F9 deliberately
    // reuses the same inputs to exercise every group without changing scope.
    const std::uint32_t narrow_center_input_bits[14] = {
        0x3bb795beu, 0x3c4698dau, 0x3c917ed2u, 0x3c1fb6e3u,
        0x3bc43ddcu, 0x3c0957adu, 0x3c0c017eu, 0x3c1e1cacu,
        0x3c740d6fu, 0x3b3a87c5u, 0x3b5352deu, 0x3bb8ee42u,
        0x3ba5b3d3u, 0x3bda58b1u};
    const std::uint32_t narrow_center_expected[18] = {
        0x3bf68406u, 0x3b87aa3au, 0x3f0ce26au, 0x3d2994c8u, 0x3b87aa3au, 0x3dcccccdu,
        0x3c3327deu, 0x3b900890u, 0x3ecdd01bu, 0x3d340ab4u, 0x3b900890u, 0x3dcccccdu,
        0x3bcf4b46u, 0x3b5b2cccu, 0x3f075615u, 0x3d08fc00u, 0x3b5b2cccu, 0x3dccccccu};
    const auto centered_inputs = unpack(narrow_center_input_bits);
    F6F9AggregationResult centered;
    check(aggregate_observed_f6f9(centered_inputs.data(), centered_inputs.size(),
                                  centered_inputs.data(), centered_inputs.size(), centered),
          "R77 centered-sigma vector succeeds");
    const auto centered_actual = flatten(centered);
    for (std::size_t i = 0; i < centered_actual.size(); ++i) {
        if (bits(centered_actual[i]) != narrow_center_expected[i]) {
            std::printf("FAIL R77 centered field %zu: got %08x expected %08x\n", i,
                        static_cast<unsigned>(bits(centered_actual[i])),
                        static_cast<unsigned>(narrow_center_expected[i]));
            ++failures;
        }
    }

    // R81 pins the F9 special branch's mulss/minss saturation. Alternating
    // 1 and 9 has positive mean 5 and population sigma 4 in every selected
    // group, so binary32(10 * F6.S) is 40 and must clamp to binary32 1.
    std::array<float, 14> saturating_f6{};
    for (std::size_t i = 0; i < saturating_f6.size(); ++i) saturating_f6[i] = i % 2 == 0 ? 1.0f : 9.0f;
    F6F9AggregationResult saturated;
    check(aggregate_observed_f6f9(saturating_f6.data(), saturating_f6.size(),
                                  f9.data(), f9.size(), saturated),
          "R81 F9 saturation vector succeeds");
    check(bits(saturated.m.f6.s) == 0x40800000u && bits(saturated.m.f9.m) == 0x3f800000u &&
              bits(saturated.m1.f9.m) == 0x3f800000u && bits(saturated.m2.f9.m) == 0x3f800000u,
          "R81 F9.M minss saturation is exercised in all three groups");

    // Values before the final 14 are outside the observed aggregation window.
    std::array<float, 16> longer_f6{};
    std::array<float, 16> longer_f9{};
    longer_f6[0] = 0.25f;
    longer_f6[1] = 0.125f;
    longer_f9[0] = 0.5f;
    longer_f9[1] = 0.0625f;
    for (std::size_t i = 0; i < f6.size(); ++i) {
        longer_f6[i + 2] = f6[i];
        longer_f9[i + 2] = f9[i];
    }
    F6F9AggregationResult longer;
    check(aggregate_observed_f6f9(longer_f6.data(), longer_f6.size(),
                                 longer_f9.data(), longer_f9.size(), longer) &&
              equal_result(longer, baseline),
          "earlier entries outside the 14-value tail are ignored");

    // Changing raw inputs must change the computed output; guards against a
    // lookup table accidentally passing the frozen vector.
    auto changed_f6 = f6;
    auto changed_f9 = f9;
    changed_f6[13] = from_bits(0x3e2a0000u);
    F6F9AggregationResult changed;
    check(aggregate_observed_f6f9(changed_f6.data(), changed_f6.size(), f9.data(), f9.size(), changed) &&
              !equal_result(changed, baseline),
          "changed raw F6 changes the result");
    changed_f9[13] = from_bits(0x3e180000u);
    check(aggregate_observed_f6f9(f6.data(), f6.size(), changed_f9.data(), changed_f9.size(), changed) &&
              !equal_result(changed, baseline),
          "changed raw F9 changes the result");

    F6F9AggregationResult output = baseline;
    check(!aggregate_observed_f6f9(nullptr, f6.size(), f9.data(), f9.size(), output) &&
              equal_result(output, baseline), "null F6 rejected atomically");
    check(!aggregate_observed_f6f9(f6.data(), f6.size(), nullptr, f9.size(), output) &&
              equal_result(output, baseline), "null F9 rejected atomically");
    check(!aggregate_observed_f6f9(f6.data(), 13, f9.data(), f9.size(), output) &&
              equal_result(output, baseline), "short F6 rejected atomically");
    check(!aggregate_observed_f6f9(f6.data(), f6.size(), f9.data(), 13, output) &&
              equal_result(output, baseline), "short F9 rejected atomically");
    auto invalid_f6 = f6;
    invalid_f6[13] = std::numeric_limits<float>::quiet_NaN();
    check(!aggregate_observed_f6f9(invalid_f6.data(), f6.size(), f9.data(), f9.size(), output) &&
              equal_result(output, baseline), "NaN F6 rejected atomically");
    auto invalid_f9 = f9;
    invalid_f9[13] = std::numeric_limits<float>::infinity();
    check(!aggregate_observed_f6f9(f6.data(), f6.size(), invalid_f9.data(), f9.size(), output) &&
              equal_result(output, baseline), "infinite F9 rejected atomically");
    invalid_f9[13] = 0.0f;
    check(!aggregate_observed_f6f9(f6.data(), f6.size(), invalid_f9.data(), f9.size(), output) &&
              equal_result(output, baseline), "zero raw F9 rejected atomically");
    invalid_f9[13] = -0.25f;
    check(!aggregate_observed_f6f9(f6.data(), f6.size(), invalid_f9.data(), f9.size(), output) &&
              equal_result(output, baseline), "negative raw F9 rejected atomically");
    std::array<float, 14> huge{};
    huge.fill(std::numeric_limits<float>::max());
    check(!aggregate_observed_f6f9(huge.data(), huge.size(), f9.data(), f9.size(), output) &&
              equal_result(output, baseline), "non-representable zero-sigma output rejected atomically");
    return failures == 0 ? 0 : 1;
}

bool read_sequence(std::size_t count, std::vector<float>& result) {
    if (count > (std::size_t{1} << 20)) return false;
    result.resize(count);
    for (std::size_t i = 0; i < count; ++i) {
        std::uint32_t word = 0;
        if (!(std::cin >> std::hex >> word)) return false;
        result[i] = from_bits(word);
    }
    return true;
}

int batch() {
    std::size_t cases = 0;
    if (!(std::cin >> std::dec >> cases) || cases == 0 || cases > 1024) {
        std::fputs("invalid case count\n", stderr);
        return 2;
    }
    for (std::size_t index = 0; index < cases; ++index) {
        std::size_t f6_count = 0;
        std::size_t f9_count = 0;
        if (!(std::cin >> std::dec >> f6_count >> f9_count)) {
            std::fputs("missing sequence lengths\n", stderr);
            return 2;
        }
        std::vector<float> raw_f6;
        std::vector<float> raw_f9;
        if (!read_sequence(f6_count, raw_f6) || !read_sequence(f9_count, raw_f9)) {
            std::fputs("malformed raw sequence\n", stderr);
            return 2;
        }
        F6F9AggregationResult result;
        if (!aggregate_observed_f6f9(raw_f6.data(), raw_f6.size(), raw_f9.data(), raw_f9.size(), result)) {
            std::fputs("raw input rejected\n", stderr);
            return 2;
        }
        const auto values = flatten(result);
        std::cout << std::hex << std::nouppercase << std::setfill('0');
        for (std::size_t i = 0; i < values.size(); ++i) {
            if (i != 0) std::cout << ' ';
            std::cout << std::setw(8) << bits(values[i]);
        }
        std::cout << '\n';
        if (!std::cout) {
            std::fputs("result write failed\n", stderr);
            return 2;
        }
    }
    std::cerr << "cases=" << cases << "\n";
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::strcmp(argv[1], "--stdin-bits") == 0) return batch();
    if (argc != 1) {
        std::fputs("usage: validate_f6f9_aggregation [--stdin-bits]\n", stderr);
        return 2;
    }
    self_test();
    if (failures != 0) return 1;
    std::puts("PASS f6f9_aggregation");
    return 0;
}
