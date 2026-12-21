#include "vibra/procdt_histogram.hpp"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

using vibra::portable::ProcdtHistogram256;
using vibra::portable::procdt_quantize_histogram;

namespace {

std::uint32_t bits(float value) {
    std::uint32_t result;
    std::memcpy(&result, &value, sizeof result);
    return result;
}

bool equal(const ProcdtHistogram256& a, const ProcdtHistogram256& b) {
    return bits(a.scale) == bits(b.scale) && a.counts == b.counts;
}

std::uint64_t total(const ProcdtHistogram256& value) {
    std::uint64_t n = 0;
    for (std::uint32_t count : value.counts) n += count;
    return n;
}

[[noreturn]] void fail(const char* message) {
    std::cerr << "FAIL procdt histogram: " << message << '\n';
    std::exit(1);
}

void check(bool condition, const char* message) {
    if (!condition) fail(message);
}

void self_test() {
    ProcdtHistogram256 result;
    check(!procdt_quantize_histogram(nullptr, 1, result),
          "null nonempty input accepted");
    check(procdt_quantize_histogram(nullptr, 0, result),
          "empty array rejected");
    check(total(result) == 0 && bits(result.scale) == bits(0.0001f),
          "empty array scale differs from native minimum contract");

    const float sentinel = std::numeric_limits<float>::max();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float values[] = {
        sentinel, -sentinel, -0.0f, 0.0f, nan, -1.0f, 1.0f, 128.0f,
    };
    check(procdt_quantize_histogram(values, 8, result),
          "sentinel/special vector rejected");
    check(total(result) == 5, "sentinel or signed zeros counted");
    check(result.counts[0] == 3, "negative/NaN did not map to bin zero");
    check(result.counts[2] == 1 && result.counts[255] == 1,
          "unit and peak samples do not occupy bins two and 255");
    check(result.scale == 128.0f, "unexpected processed-data scale");

    const float small[] = {1.0e-9f, 2.0e-9f};
    check(procdt_quantize_histogram(small, 2, result), "small rejected");
    check(result.scale == 1.0e-4f, "minimum peak floor failed");
    check(total(result) == 2, "small values dropped");

    const float one[] = {1.0f};
    check(procdt_quantize_histogram(one, 1, result), "unit rejected");
    check(result.scale == 1.0f && result.counts[255] == 1,
          "ceiling/divided scale or rounding failed");

    std::vector<float> many(1024, 7.0f);
    check(procdt_quantize_histogram(many.data(), many.size(), result),
          "repeated samples rejected");
    check(total(result) == many.size() && result.counts[255] == many.size(),
          "counts do not accumulate per sample");
}

std::uint64_t fnv1a(const ProcdtHistogram256& value) {
    std::uint64_t h = 1469598103934665603ULL;
    auto add = [&](std::uint8_t byte) {
        h ^= byte;
        h *= 1099511628211ULL;
    };
    const std::uint32_t scale_bits = bits(value.scale);
    for (int shift = 0; shift < 32; shift += 8)
        add(static_cast<std::uint8_t>(scale_bits >> shift));
    for (std::uint32_t count : value.counts)
        for (int shift = 0; shift < 32; shift += 8)
            add(static_cast<std::uint8_t>(count >> shift));
    return h;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc == 2 && std::string(argv[1]) == "--batch") {
        std::size_t count = 0;
        while (std::cin >> count) {
            std::vector<float> samples(count);
            for (float& x : samples) {
                std::uint32_t raw;
                std::cin >> std::hex >> raw >> std::dec;
                std::memcpy(&x, &raw, sizeof x);
            }
            if (!std::cin) return 2;
            ProcdtHistogram256 result;
            if (!procdt_quantize_histogram(samples.data(), count, result))
                return 2;
            std::cout << std::hex << std::setfill('0') << std::setw(8)
                      << bits(result.scale);
            for (std::uint32_t n : result.counts)
                std::cout << ' ' << std::setw(8) << n;
            std::cout << '\n';
        }
        return 0;
    }
    if (argc != 1) return 2;
    self_test();
    std::cout << "PASS procdt_histogram portable leaf; independent native "
                 "comparison is performed by tools/compare_procdt_histogram_native.py\n";
    return 0;
}
