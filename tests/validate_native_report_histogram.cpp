#include "vibra/native_report_histogram.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>

using vibra::portable::NativeHistogramEntry256;

namespace {

int failures = 0;

std::uint32_t bits(float value) {
    std::uint32_t result;
    std::memcpy(&result, &value, sizeof(result));
    return result;
}

void expect(bool condition, const char* label) {
    if (!condition) {
        std::cerr << "FAIL " << label << '\n';
        ++failures;
    }
}

bool reads_failed(const std::istream& stream) {
    return stream.bad() || (stream.fail() && !stream.eof());
}

void dump(const NativeHistogramEntry256& value) {
    std::cout << "OK";
    for (auto count : value.counts) std::cout << ' ' << count;
    std::cout << ' ' << std::hexfloat << value.sum << ' ' << value.maximum
              << std::defaultfloat << ' ' << value.maximum_index << ' '
              << value.processed << '\n';
}

}  // namespace

int main(int argc, char** argv) {
    std::array<float, 3> f_samples{0.49f, -0.51f, -1.6f};
    NativeHistogramEntry256 value;
    expect(vibra::portable::native_histogram_f_entries(f_samples.data(), f_samples.size(), 7, value),
           "F valid domain");
    // Biased values: 0.99 -> skip, -0.01 -> skip, -1.1 -> int -1 -> bin 0.
    expect(value.counts[0] == 1 && value.processed == 1, "F biased zero and negative bin");
    expect(value.sum == -1.1f && value.maximum == 0.49f && value.maximum_index == 7,
           "F initial raw maximum retained");

    std::array<float, 4> half_samples{0.49f, 0.5f, 0.5f, 255.9f};
    expect(vibra::portable::native_histogram_f_entries(half_samples.data(), half_samples.size(), 10, value),
           "F half rounding");
    expect(value.counts[1] == 2 && value.counts[255] == 1 && value.processed == 3, "F half away from zero");
    const float largest_biased = 255.9f + 0.5f;
    expect(value.maximum == largest_biased && value.maximum_index == 13 &&
           bits(value.sum) == bits(1.0f + 1.0f + largest_biased),
           "F sequential sum and latest equal maximum");

    std::array<float, 2> bad{1.0f, std::nanf("")};
    expect(!vibra::portable::native_histogram_f_entries(bad.data(), bad.size(), 0, value), "F rejects NaN");
    expect(value.counts[0] == 0 && value.processed == 0, "F clears on rejection");

    std::array<float, 8> n_samples{0.0f, 0.5f, 1.5f, 2.5f, 3.5f, 255.0f, 255.49f, 300.0f};
    expect(vibra::portable::native_histogram_n_entries(n_samples.data(), n_samples.size(), value), "N valid domain");
    // nearest-even: 0, 0, 2, 2, 4, 255, 255, 255.
    expect(value.counts[0] == 2 && value.counts[2] == 2 && value.counts[4] == 1 && value.counts[255] == 3,
           "N nearest-even and saturation");
    std::array<float, 2> negative{-2.0f, 0.25f};
    expect(!vibra::portable::native_histogram_n_entries(negative.data(), negative.size(), value), "N rejects negative word");
    expect(value.counts[0] == 0, "N clears on rejection");

    // A native frame clears each worker array once and calls the F entry
    // helper for multiple rows. Counts survive those calls; aux statistics
    // describe just the most recent call.
    NativeHistogramEntry256 accumulated;
    std::array<float, 1> f_first{1.0f};
    std::array<float, 2> f_second{0.5f, 300.0f};
    expect(vibra::portable::native_histogram_f_entries_accumulate(f_first.data(), f_first.size(), 0, accumulated),
           "FA first call");
    expect(vibra::portable::native_histogram_f_entries_accumulate(f_second.data(), f_second.size(), 3, accumulated),
           "FA second call");
    expect(accumulated.counts[1] == 2 && accumulated.counts[255] == 1,
           "FA counts persist and new bins add");
    expect(accumulated.processed == 2 && accumulated.sum == 301.5f &&
           accumulated.maximum == 300.5f && accumulated.maximum_index == 4,
           "FA per-call aux fields replace previous call");
    const auto saved_accumulated = accumulated;
    expect(!vibra::portable::native_histogram_f_entries_accumulate(bad.data(), bad.size(), 0, accumulated),
           "FA rejects NaN");
    expect(accumulated.counts == saved_accumulated.counts &&
           bits(accumulated.sum) == bits(saved_accumulated.sum) &&
           accumulated.processed == saved_accumulated.processed,
           "FA rejection preserves previous counts and aux fields");

    // The native N incrementer likewise adds into an existing count array.
    NativeHistogramEntry256 word_counts;
    std::array<float, 2> n_first{1.0f, 1.5f};
    std::array<float, 2> n_second{2.5f, 300.0f};
    expect(vibra::portable::native_histogram_n_entries_accumulate(n_first.data(), n_first.size(), word_counts),
           "NA first call");
    expect(vibra::portable::native_histogram_n_entries_accumulate(n_second.data(), n_second.size(), word_counts),
           "NA second call");
    expect(word_counts.counts[1] == 1 && word_counts.counts[2] == 2 && word_counts.counts[255] == 1,
           "NA counts add across calls");
    expect(!vibra::portable::native_histogram_n_entries_accumulate(negative.data(), negative.size(), word_counts),
           "NA rejects negative word");
    expect(word_counts.counts[1] == 1 && word_counts.counts[2] == 2 && word_counts.counts[255] == 1,
           "NA rejection preserves previous counts");

    if (argc == 2 && std::string(argv[1]) == "--batch") {
        std::size_t cases = 0;
        std::string mode;
        std::size_t count = 0;
        std::int32_t base = 0;
        NativeHistogramEntry256 accumulated_f, accumulated_n;
        while (std::cin >> mode >> count >> base) {
            std::array<float, 4096> samples{};
            if (count == 0 || count > samples.size()) {
                std::cerr << "FAIL invalid batch count\n";
                return 2;
            }
            bool valid = true;
            for (std::size_t i = 0; i < count; ++i) {
                std::uint32_t bits = 0;
                if (!(std::cin >> std::hex >> bits >> std::dec)) {
                    valid = false;
                    break;
                }
                std::memcpy(&samples[i], &bits, sizeof(float));
            }
            if (!valid || reads_failed(std::cin)) {
                std::cerr << "FAIL invalid batch input\n";
                return 2;
            }
            bool accepted = false;
            if (mode == "F") {
                accepted = vibra::portable::native_histogram_f_entries(samples.data(), count, base, value);
                if (accepted) dump(value);
            } else if (mode == "N") {
                accepted = vibra::portable::native_histogram_n_entries(samples.data(), count, value);
                if (accepted) dump(value);
            } else if (mode == "FA") {
                accepted = vibra::portable::native_histogram_f_entries_accumulate(samples.data(), count, base, accumulated_f);
                if (accepted) dump(accumulated_f);
            } else if (mode == "NA") {
                accepted = vibra::portable::native_histogram_n_entries_accumulate(samples.data(), count, accumulated_n);
                if (accepted) dump(accumulated_n);
            }
            if (!accepted) {
                std::cerr << "FAIL unexpected rejected native-comparison case\n";
                return 2;
            }
            ++cases;
        }
        if (reads_failed(std::cin)) {
            std::cerr << "FAIL batch stream\n";
            return 2;
        }
        std::cout << "CASES " << cases << '\n';
    }
    if (failures != 0) return 1;
    if (argc == 1) std::cout << "PASS native report histogram entry vectors\n";
    return 0;
}
