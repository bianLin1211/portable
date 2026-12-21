#include "vibra/gaussian_kernel.hpp"
#include "vibra/gaussian_sample.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr std::uint32_t guard_bits = 0xA5A5A55Au;
constexpr const char *fixture_name = "native_upstream_gaussian_sample_vectors.tsv";
constexpr const char *header =
    "case\twidth\theight\tx\ty\tkernel_width\tkernel_height\tsubtract\t"
    "output_mode\tradius_bits\tsource_bits\tweights_bits\toriginal_bits\tvalue_bits";

float from_bits(std::uint32_t u) {
    float value;
    std::memcpy(&value, &u, sizeof value);
    return value;
}

std::uint32_t to_bits(float value) {
    std::uint32_t u;
    std::memcpy(&u, &value, sizeof u);
    return u;
}

int nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool parse_word(std::string_view text, std::uint32_t &out) {
    if (text.size() != 8) return false;
    std::uint32_t value = 0;
    for (char c : text) {
        const int n = nibble(c);
        if (n < 0) return false;
        value = (value << 4) | static_cast<std::uint32_t>(n);
    }
    out = value;
    return true;
}

bool parse_words(std::string_view text, std::vector<float> &out) {
    if (text.empty() || text.size() % 8 != 0) return false;
    out.resize(text.size() / 8);
    for (std::size_t i = 0; i < out.size(); ++i) {
        std::uint32_t bits = 0;
        if (!parse_word(text.substr(i * 8, 8), bits)) return false;
        out[i] = from_bits(bits);
    }
    return true;
}

bool parse_i32(std::string_view text, std::int32_t &out) {
    if (text.empty() || text.size() > 11) return false;
    std::size_t pos = 0;
    bool negative = false;
    if (text[0] == '-') {
        negative = true;
        pos = 1;
        if (pos == text.size()) return false;
    }
    std::uint64_t magnitude = 0;
    for (; pos < text.size(); ++pos) {
        if (text[pos] < '0' || text[pos] > '9') return false;
        magnitude = magnitude * 10 + static_cast<unsigned>(text[pos] - '0');
        if (magnitude > 2147483648ull) return false;
    }
    if (negative) {
        if (magnitude > 2147483648ull) return false;
        out = magnitude == 2147483648ull
                  ? std::numeric_limits<std::int32_t>::min()
                  : -static_cast<std::int32_t>(magnitude);
    } else {
        if (magnitude > 2147483647ull) return false;
        out = static_cast<std::int32_t>(magnitude);
    }
    return true;
}

std::vector<std::string_view> split_tabs(const std::string &line) {
    std::vector<std::string_view> fields;
    std::string_view all(line);
    std::size_t start = 0;
    for (;;) {
        const std::size_t tab = all.find('\t', start);
        fields.push_back(all.substr(start, tab == std::string_view::npos ? tab : tab - start));
        if (tab == std::string_view::npos) break;
        start = tab + 1;
    }
    return fields;
}

bool same_bits(const std::vector<float> &a, const std::vector<float> &b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (to_bits(a[i]) != to_bits(b[i])) return false;
    }
    return true;
}

}  // namespace

int main(int argc, char **argv) {
    if (argc != 2) return 64;
    std::string fixture(argv[1]);
    fixture += '/';
    fixture += fixture_name;
    std::ifstream input(fixture, std::ios::binary);
    std::string line;
    bool have_header = input && static_cast<bool>(std::getline(input, line));
    if (have_header && !line.empty() && line.back() == '\r') line.pop_back();
    if (!have_header || line != header) return 1;

    std::size_t rows = 0;
    std::size_t exact_value_bits = 0;
    std::size_t exact_original_bits = 0;
    std::size_t null_original_sentinels = 0;
    std::size_t generated_weight_bits = 0;
    std::size_t source_words_preserved = 0;
    std::size_t weight_words_preserved = 0;

    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        const std::vector<std::string_view> f = split_tabs(line);
        if (f.size() != 14 || f[0].empty()) return 3;
        const std::string name(f[0]);
        std::int32_t width = 0, height = 0, x = 0, y = 0, kw = 0, kh = 0;
        if (!parse_i32(f[1], width) || !parse_i32(f[2], height) ||
            !parse_i32(f[3], x) || !parse_i32(f[4], y) ||
            !parse_i32(f[5], kw) || !parse_i32(f[6], kh) ||
            width <= 0 || height <= 0 || x < 0 || x >= width || y < 0 || y >= height ||
            kw <= 0 || kh <= 0 || kw > width || kh > height) return 3;
        if ((f[7] != "true" && f[7] != "false") ||
            (f[8] != "ptr" && f[8] != "null")) return 3;
        const bool subtract = f[7] == "true";
        const bool has_original_output = f[8] == "ptr";

        std::vector<float> source;
        std::vector<float> weights;
        if (!parse_words(f[10], source) || !parse_words(f[11], weights)) return 3;
        const std::size_t source_count = static_cast<std::size_t>(width) *
                                         static_cast<std::size_t>(height);
        const std::size_t weight_count = static_cast<std::size_t>(kw) *
                                         static_cast<std::size_t>(kh);
        if (source.size() != source_count || weights.size() != weight_count) return 3;

        if (f[9] != "-") {
            std::uint32_t radius_bits = 0;
            if (!parse_word(f[9], radius_bits)) return 3;
            std::vector<float> generated(weight_count + 8, from_bits(guard_bits));
            std::size_t written = 0;
            if (!vibra::gaussian_kernel_weights_2d(from_bits(radius_bits), kw, kh,
                                                   generated.data(), weight_count,
                                                   written) ||
                written != weight_count) {
                std::fprintf(stderr, "generated weights failed: %s\n", name.c_str());
                return 4;
            }
            for (std::size_t i = 0; i < weight_count; ++i) {
                if (to_bits(generated[i]) != to_bits(weights[i])) {
                    std::fprintf(stderr, "generated weight mismatch: %s index=%zu\n",
                                 name.c_str(), i);
                    return 4;
                }
                ++generated_weight_bits;
            }
            for (std::size_t i = weight_count; i < generated.size(); ++i) {
                if (to_bits(generated[i]) != guard_bits) return 4;
            }
        } else if (name.rfind("native_gauss_", 0) == 0 ||
                   name.rfind("full_frame_", 0) == 0) {
            return 3;
        }

        std::uint32_t original_value_bits = 0;
        if (has_original_output) {
            if (!parse_word(f[12], original_value_bits)) return 3;
        } else if (f[12] != "-") {
            return 3;
        }
        std::uint32_t expected_value_bits = 0;
        if (!parse_word(f[13], expected_value_bits)) return 3;

        const std::vector<float> source_before = source;
        const std::vector<float> weights_before = weights;
        float original = from_bits(guard_bits);
        float value = from_bits(guard_bits);
        if (!vibra::gaussian_weighted_sample(
                source.data(), width, height, x, y, weights.data(), kw, kh,
                subtract, has_original_output ? &original : nullptr, value)) {
            std::fprintf(stderr, "portable sample rejected native row: %s\n", name.c_str());
            return 5;
        }
        if (to_bits(value) != expected_value_bits) {
            std::fprintf(stderr, "sample mismatch: %s expected=%08x actual=%08x\n",
                         name.c_str(), expected_value_bits, to_bits(value));
            return 5;
        }
        ++exact_value_bits;
        if (has_original_output) {
            const std::size_t original_index =
                static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
                static_cast<std::size_t>(x);
            if (to_bits(original) != original_value_bits ||
                to_bits(original) != to_bits(source[original_index])) {
                std::fprintf(stderr, "original output mismatch: %s\n", name.c_str());
                return 6;
            }
            ++exact_original_bits;
        } else {
            if (to_bits(original) != guard_bits) return 6;
            ++null_original_sentinels;
        }
        if (!same_bits(source, source_before) || !same_bits(weights, weights_before)) {
            std::fprintf(stderr, "input buffer changed: %s\n", name.c_str());
            return 7;
        }
        source_words_preserved += source.size();
        weight_words_preserved += weights.size();
        ++rows;
    }

    std::vector<float> img = {1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f};
    std::vector<float> kernel = {0.25f, 0.5f, -0.125f, 0.375f};
    std::size_t invalid_contracts = 0;
    auto rejected = [&](std::string_view label, const float *s, std::int32_t w,
                        std::int32_t h, std::int32_t px, std::int32_t py,
                        const float *wt, std::int32_t kw, std::int32_t kh,
                        bool subtract) {
        float original = from_bits(guard_bits);
        float value = from_bits(guard_bits);
        const bool ok = vibra::gaussian_weighted_sample(s, w, h, px, py, wt, kw, kh,
                                                        subtract, &original, value);
        if (!ok && to_bits(value) == 0u && to_bits(original) == guard_bits) {
            ++invalid_contracts;
        } else {
            std::fprintf(stderr, "unexpected invalid result: %.*s\n",
                         static_cast<int>(label.size()), label.data());
        }
    };
    const std::int32_t imax = std::numeric_limits<std::int32_t>::max();
    rejected("null source", nullptr, 3, 2, 0, 0, kernel.data(), 2, 2, false);
    rejected("null weights", img.data(), 3, 2, 0, 0, nullptr, 2, 2, false);
    rejected("width zero", img.data(), 0, 2, 0, 0, kernel.data(), 2, 2, false);
    rejected("width negative", img.data(), -1, 2, 0, 0, kernel.data(), 2, 2, false);
    rejected("height zero", img.data(), 3, 0, 0, 0, kernel.data(), 2, 2, false);
    rejected("height negative", img.data(), 3, -1, 0, 0, kernel.data(), 2, 2, false);
    rejected("x negative", img.data(), 3, 2, -1, 0, kernel.data(), 2, 2, false);
    rejected("x at width", img.data(), 3, 2, 3, 0, kernel.data(), 2, 2, false);
    rejected("y negative", img.data(), 3, 2, 0, -1, kernel.data(), 2, 2, false);
    rejected("y at height", img.data(), 3, 2, 0, 2, kernel.data(), 2, 2, false);
    rejected("kernel width zero", img.data(), 3, 2, 0, 0, kernel.data(), 0, 2, false);
    rejected("kernel width negative", img.data(), 3, 2, 0, 0, kernel.data(), -1, 2, false);
    rejected("kernel wider than image", img.data(), 3, 2, 0, 0, kernel.data(), 4, 2, false);
    rejected("kernel height zero", img.data(), 3, 2, 0, 0, kernel.data(), 2, 0, false);
    rejected("kernel height negative", img.data(), 3, 2, 0, 0, kernel.data(), 2, -1, false);
    rejected("kernel taller than image", img.data(), 3, 2, 0, 0, kernel.data(), 2, 3, false);
    rejected("image product overflow", img.data(), imax, 2, 0, 0, kernel.data(), 1, 1, false);
    rejected("width plus kernel overflow", img.data(), imax, 1, 0, 0, kernel.data(), 2, 1, false);
    rejected("height plus kernel overflow", img.data(), 1, imax, 0, 0, kernel.data(), 1, 2, false);

    std::vector<float> bad_source = img;
    bad_source[0] = std::numeric_limits<float>::quiet_NaN();
    rejected("NaN source", bad_source.data(), 3, 2, 0, 0, kernel.data(), 2, 2, false);
    bad_source = img;
    bad_source[0] = std::numeric_limits<float>::infinity();
    rejected("infinite source", bad_source.data(), 3, 2, 0, 0, kernel.data(), 2, 2, false);
    std::vector<float> bad_weight = kernel;
    bad_weight[0] = std::numeric_limits<float>::quiet_NaN();
    rejected("NaN weight", img.data(), 3, 2, 0, 0, bad_weight.data(), 2, 2, false);
    bad_weight = kernel;
    bad_weight[0] = std::numeric_limits<float>::infinity();
    rejected("infinite weight", img.data(), 3, 2, 0, 0, bad_weight.data(), 2, 2, false);

    const float huge = std::numeric_limits<float>::max();
    const float overflow_source[] = {huge};
    const float two_weight[] = {2.0f};
    rejected("product overflow", overflow_source, 1, 1, 0, 0, two_weight, 1, 1, false);
    const float running_source[] = {huge, huge};
    const float running_weight[] = {0.75f, 0.75f};
    rejected("running sum overflow", running_source, 2, 1, 0, 0, running_weight, 2, 1, false);
    const float difference_source[] = {-huge};
    const float difference_weight[] = {-0.5f};
    rejected("difference overflow", difference_source, 1, 1, 0, 0,
             difference_weight, 1, 1, true);

    float aliased = from_bits(guard_bits);
    if (vibra::gaussian_weighted_sample(img.data(), 3, 2, 0, 0, kernel.data(), 2, 2,
                                        true, &aliased, aliased) ||
        to_bits(aliased) != 0u) {
        return 8;
    }
    ++invalid_contracts;

    if (rows != 34 || exact_value_bits != 34 || exact_original_bits != 31 ||
        null_original_sentinels != 3 || generated_weight_bits != 273 ||
        invalid_contracts != 27) {
        std::fprintf(stderr, "unexpected totals rows=%zu values=%zu originals=%zu null=%zu "
                     "generated=%zu invalid=%zu\n", rows, exact_value_bits,
                     exact_original_bits, null_original_sentinels,
                     generated_weight_bits, invalid_contracts);
        return 9;
    }
    std::printf(
        "PASS upstream_gaussian_sample rows=%zu exact_value_bits=%zu "
        "exact_original_bits=%zu null_original_sentinels=%zu "
        "generated_weight_bits=%zu source_words_preserved=%zu "
        "weight_words_preserved=%zu invalid_contracts=%zu/%zu all_exact=true\n",
        rows, exact_value_bits, exact_original_bits, null_original_sentinels,
        generated_weight_bits, source_words_preserved, weight_words_preserved,
        invalid_contracts, std::size_t{27});
    return 0;
}
