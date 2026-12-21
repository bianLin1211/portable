#include "vibra/native_report_row_histograms.hpp"

#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>
#include <vector>

using vibra::portable::NativeReportRowHistograms256;
using vibra::portable::produce_native_report_row_histograms;

namespace {

bool matches(const NativeReportRowHistograms256& actual,
             const std::vector<std::pair<std::uint32_t, std::uint32_t>>& f,
             const std::vector<std::pair<std::uint32_t, std::uint32_t>>& n,
             const std::vector<std::pair<std::uint32_t, std::uint32_t>>& u) {
    NativeReportRowHistograms256 expected{};
    for (const auto& item : f) expected.f_aux[item.first] = item.second;
    for (const auto& item : n) expected.n_raw[item.first] = item.second;
    for (const auto& item : u) expected.n_used[item.first] = item.second;
    return actual.f_aux == expected.f_aux && actual.n_raw == expected.n_raw &&
           actual.n_used == expected.n_used;
}

float from_bits(std::uint32_t value) {
    float result;
    static_assert(sizeof(result) == sizeof(value));
    std::memcpy(&result, &value, sizeof(result));
    return result;
}

bool selftests() {
    int checks = 0;
    NativeReportRowHistograms256 out;

    // One row: two nonempty F segments, even/nearest N rounding, clamping,
    // double-add of half to the already biased F maximum for the used vote,
    // and clearing of bin zero after counting.
    {
        const float samples[] = {0.0f, 1.4f, 2.5f, 255.7f};
        const std::int32_t left[] = {0};
        const std::int32_t right[] = {4};
        if (!produce_native_report_row_histograms(samples, 1, 4, 2, left, right, out)) {
            return false;
        }
        if (!matches(out, {{1, 1}, {3, 1}, {255, 1}},
                     {{1, 1}, {2, 1}, {255, 1}}, {{2, 1}, {255, 1}})) return false;
        ++checks;
    }

    // Ties for N go to even; F uses biased truncation. The two rows also test
    // row-major strides, top-bin clamping and a right bound equal to width.
    {
        const float samples[] = {0.49f, 0.5f, 1.5f, 2.5f, 3.5f, 300.0f,
                                 0.0f, 0.5f, 1.0f, 1.5f, 2.0f, 2.5f};
        const std::int32_t left[] = {0, 0};
        const std::int32_t right[] = {6, 6};
        if (!produce_native_report_row_histograms(samples, 2, 6, 3, left, right, out)) {
            return false;
        }
        // Row 0 F: P .49,.5,1.5 -> biased .99(0),1(1),2(2);
        // Q 2.5,3.5,300 -> biased 3(3),4(4),300.5(clamp 255).
        // Row 1 F: P 0,.5,1 -> biased .5(0),1(1),1.5(1);
        // Q 1.5,2,2.5 -> biased 2(2),2.5(2),3(3).
        // N retains even rounding bins 1, five in 2, one in 4 and clamped
        // 255. Used votes add .5f to each call's biased F maximum.
        if (!matches(out, {{1, 3}, {2, 3}, {3, 2}, {4, 1}, {255, 1}},
                     {{1, 1}, {2, 5}, {4, 1}, {255, 1}}, {{2, 2}, {3, 1}, {255, 1}})) return false;
        ++checks;
    }

    // With no positive-length F segment the native producer still publishes:
    // F counts stay empty, but both present bounds (even the zero-length Q
    // range) vote using the first sample at their starting column.
    {
        const float samples[] = {0.2f, 1.4f, 2.5f, 3.5f, 4.5f, 5.5f, 6.5f, 7.5f};
        const std::int32_t left[] = {6};
        const std::int32_t right[] = {4};
        if (!produce_native_report_row_histograms(samples, 1, 8, 4, left, right, out)) {
            return false;
        }
        if (!matches(out, {}, {{1, 1}, {2, 1}, {4, 2}, {6, 2}, {8, 1}}, {{5, 1}, {7, 1}})) {
            return false;
        }
        ++checks;
    }

    // Small positive values: all F entries with integer biased result zero
    // are ignored in counts, while each nonempty segment still gives a used
    // vote at bin zero; all three native bin-zero clearings remove those.
    {
        const float samples[] = {0.1f, 0.1f, 0.1f};
        const std::int32_t left[] = {0};
        const std::int32_t right[] = {3};
        if (!produce_native_report_row_histograms(samples, 1, 3, 1, left, right, out)) {
            return false;
        }
        if (!matches(out, {}, {}, {})) return false;
        ++checks;
    }

    // A rejected domain leaves a prior result bit-for-bit untouched.
    {
        out = {};
        out.f_aux[7] = 42;
        out.n_raw[8] = 43;
        out.n_used[9] = 44;
        const float bad_sample[] = {-0.01f, 1.0f, 2.0f};
        const std::int32_t zero[] = {0};
        const std::int32_t three[] = {3};
        if (produce_native_report_row_histograms(bad_sample, 1, 3, 1, zero, three, out)) {
            return false;
        }
        if (out.f_aux[7] != 42 || out.n_raw[8] != 43 || out.n_used[9] != 44) return false;
        ++checks;
        const float good[] = {1.0f, 2.0f, 3.0f};
        const std::int32_t too_wide[] = {3};
        if (produce_native_report_row_histograms(good, 1, 3, 1, too_wide, three, out)) {
            return false;
        }
        if (out.f_aux[7] != 42 || out.n_raw[8] != 43 || out.n_used[9] != 44) return false;
        ++checks;
        if (produce_native_report_row_histograms(good, 1, 3, 0, zero, three, out)) {
            return false;
        }
        if (out.f_aux[7] != 42 || out.n_raw[8] != 43 || out.n_used[9] != 44) return false;
        ++checks;
        const std::int32_t too_far[] = {4};
        if (produce_native_report_row_histograms(good, 1, 3, 1, zero, too_far, out)) {
            return false;
        }
        if (out.f_aux[7] != 42 || out.n_raw[8] != 43 || out.n_used[9] != 44) return false;
        ++checks;
    }

    std::cout << "PASS native_report_row_histograms checks=" << checks << "\n";
    return true;
}

bool batch() {
    std::size_t cases = 0;
    if (!(std::cin >> cases)) return false;
    for (std::size_t c = 0; c < cases; ++c) {
        std::size_t rows = 0, width = 0;
        std::int32_t split = 0;
        if (!(std::cin >> rows >> width >> split) || rows == 0 || width == 0 ||
            rows > 100000 || width > 100000 || rows > 100000 / width) return false;
        std::vector<float> samples(rows * width);
        std::vector<std::int32_t> left(rows), right(rows);
        for (std::size_t r = 0; r < rows; ++r) {
            if (!(std::cin >> left[r] >> right[r])) return false;
            for (std::size_t col = 0; col < width; ++col) {
                std::string word;
                if (!(std::cin >> word)) return false;
                std::size_t used = 0;
                unsigned long value = 0;
                try {
                    value = std::stoul(word, &used, 16);
                } catch (...) {
                    return false;
                }
                if (used != word.size() || value > 0xffffffffUL) return false;
                samples[r * width + col] = from_bits(static_cast<std::uint32_t>(value));
            }
        }
        NativeReportRowHistograms256 result;
        if (!produce_native_report_row_histograms(samples.data(), rows, width, split,
                                                  left.data(), right.data(), result)) {
            return false;
        }
        std::cout << "OK";
        for (std::uint32_t count : result.f_aux) std::cout << ' ' << count;
        for (std::uint32_t count : result.n_raw) std::cout << ' ' << count;
        for (std::uint32_t count : result.n_used) std::cout << ' ' << count;
        std::cout << '\n';
    }
    return static_cast<bool>(std::cout);
}

}  // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 2 && std::string(argv[1]) == "--batch") {
            return batch() ? 0 : 1;
        }
        return selftests() ? 0 : 1;
    } catch (...) {
        return 1;
    }
}
