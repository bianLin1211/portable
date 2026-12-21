#include "vibra/gaussian_kernel.hpp"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

namespace {

constexpr std::size_t guard_words = 8;
constexpr std::uint32_t guard_bits = 0xA5A5A55Au;
constexpr const char *fixture_name = "native_upstream_gaussian_vectors.tsv";
constexpr const char *header =
    "case\twidth\theight\tradius_bits\toutput_hex";

float from_bits(std::uint32_t bits) {
    float value;
    std::memcpy(&value, &bits, sizeof value);
    return value;
}

std::uint32_t to_bits(float value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, sizeof bits);
    return bits;
}

int nibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool parse_hex32(const std::string &text, std::size_t offset, std::uint32_t &out) {
    if (offset + 8 > text.size()) return false;
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < 8; ++i) {
        const int n = nibble(text[offset + i]);
        if (n < 0) return false;
        value = (value << 4) | static_cast<std::uint32_t>(n);
    }
    out = value;
    return true;
}

bool parse_i32(const std::string &text, std::int32_t &out) {
    if (text.empty() || text.size() > 10) return false;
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

bool unchanged(const std::vector<float> &buffer) {
    for (float value : buffer) {
        if (to_bits(value) != guard_bits) return false;
    }
    return true;
}

}  // namespace

int main(int argc, char **argv) {
    if (argc != 2) return 64;
    const std::string supplied = argv[1];
    std::ifstream input(supplied, std::ios::binary);
    std::string line;
    bool have_header = input && static_cast<bool>(std::getline(input, line));
    if (!have_header) {
        input.close();
        input.clear();
        input.open(supplied + "/" + fixture_name, std::ios::binary);
        have_header = input && static_cast<bool>(std::getline(input, line));
    }
    if (!input) return 2;
    if (!have_header) return 1;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line != header) return 1;

    std::size_t rows = 0;
    std::size_t exact_words = 0;
    std::size_t exact_guards = 0;
    std::size_t symmetry_checks = 0;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        const std::size_t t1 = line.find('\t');
        const std::size_t t2 = line.find('\t', t1 + 1);
        const std::size_t t3 = line.find('\t', t2 + 1);
        const std::size_t t4 = line.find('\t', t3 + 1);
        if (t1 == std::string::npos || t2 == std::string::npos ||
            t3 == std::string::npos || t4 == std::string::npos) return 3;
        const std::string name = line.substr(0, t1);
        std::int32_t width = 0;
        std::int32_t height = 0;
        std::uint32_t radius_bits = 0;
        if (name.empty() || t4 - t3 - 1 != 8 ||
            !parse_i32(line.substr(t1 + 1, t2 - t1 - 1), width) ||
            !parse_i32(line.substr(t2 + 1, t3 - t2 - 1), height) ||
            !parse_hex32(line, t3 + 1, radius_bits)) {
            return 3;
        }
        const std::string hex = line.substr(t4 + 1);
        if (width <= 0 || height <= 0) return 3;
        const std::size_t count = static_cast<std::size_t>(width) *
                                  static_cast<std::size_t>(height);
        if (hex.size() != count * 8) return 3;
        const float radius = from_bits(radius_bits);
        std::vector<float> output(count + guard_words, from_bits(guard_bits));
        std::size_t written = std::numeric_limits<std::size_t>::max();
        if (!vibra::gaussian_kernel_weights_2d(radius, width, height,
                                              output.data(), count, written) ||
            written != count) {
            std::fprintf(stderr, "gaussian call failed: %s\n", name.c_str());
            return 4;
        }
        for (std::size_t i = 0; i < count; ++i) {
            std::uint32_t expected = 0;
            if (!parse_hex32(hex, i * 8, expected)) return 3;
            // Native hex prints the four bytes in memory order.
            expected = (expected >> 24) | ((expected >> 8) & 0x0000FF00u) |
                       ((expected << 8) & 0x00FF0000u) | (expected << 24);
            const std::uint32_t actual = to_bits(output[i]);
            if (actual != expected) {
                std::fprintf(stderr,
                             "weight mismatch %s index=%zu expected=%08x actual=%08x\n",
                             name.c_str(), i, expected, actual);
                return 4;
            }
            ++exact_words;
        }
        for (std::size_t i = count; i < output.size(); ++i) {
            if (to_bits(output[i]) != guard_bits) return 5;
            ++exact_guards;
        }
        // Native order is rows of `width` columns.  Gaussian weights are
        // symmetric in the two coordinates; this checks layout independently
        // of the byte comparison on the deliberately asymmetric fixtures.
        if (name == "two_by_three_r1") {
            std::vector<float> transpose(6 + guard_words, from_bits(guard_bits));
            std::size_t transpose_written = 0;
            if (!vibra::gaussian_kernel_weights_2d(radius, 3, 2,
                                                  transpose.data(), 6,
                                                  transpose_written) ||
                transpose_written != 6) return 4;
            for (std::int32_t row = 0; row < 2; ++row) {
                for (std::int32_t column = 0; column < 3; ++column) {
                    const std::size_t source = static_cast<std::size_t>(row) * 3u +
                                               static_cast<std::size_t>(column);
                    const std::size_t target = static_cast<std::size_t>(column) * 2u +
                                               static_cast<std::size_t>(row);
                    if (to_bits(transpose[source]) != to_bits(output[target])) return 6;
                    ++symmetry_checks;
                }
            }
        }
        ++rows;
    }

    std::size_t invalid_contracts = 0;
    auto rejected = [&](float radius, std::int32_t width, std::int32_t height,
                        float *output, std::size_t capacity) {
        std::vector<float> probe(output, output + capacity);
        std::size_t written = 12345;
        const bool ok = vibra::gaussian_kernel_weights_2d(
            radius, width, height, output, capacity, written);
        const bool kept = unchanged(probe);
        if (!ok && written == 0 && kept) {
            ++invalid_contracts;
        } else {
            std::fprintf(stderr,
                         "unexpected contract result radius=%08x width=%d height=%d "
                         "capacity=%zu ok=%d written=%zu unchanged=%d\n",
                         to_bits(radius), width, height, capacity, static_cast<int>(ok),
                         written, static_cast<int>(kept));
        }
        return !ok && written == 0 && kept;
    };
    std::vector<float> scratch(128, from_bits(guard_bits));
    const float r10 = from_bits(0x41200000u);
    {
        std::size_t written = 12345;
        if (vibra::gaussian_kernel_weights_2d(r10, 8, 8, nullptr, 64, written) ||
            written != 0) {
            return 7;
        }
        ++invalid_contracts;
    }
    if (!rejected(r10, 0, 4, scratch.data(), scratch.size())) return 7;
    if (!rejected(r10, -1, 4, scratch.data(), scratch.size())) return 7;
    if (!rejected(r10, 4, 0, scratch.data(), scratch.size())) return 7;
    if (!rejected(r10, 4, -1, scratch.data(), scratch.size())) return 7;
    if (!rejected(r10, 8, 8, scratch.data(), 63)) return 7;
    if (!rejected(r10, std::numeric_limits<std::int32_t>::max(), 2,
                  scratch.data(), scratch.size())) return 7;
    if (!rejected(r10, 46341, 46341, scratch.data(), scratch.size())) return 7;
    for (std::uint32_t bits : {0x00000000u, 0xbf800000u, 0x00000001u,
                               0x0da24260u, 0x60ad78ecu, 0x60ad78edu,
                               0x7fc00000u, 0x7f800000u}) {
        if (!rejected(from_bits(bits), 4, 4, scratch.data(), scratch.size())) return 8;
    }
    if (invalid_contracts != 16) return 7;
    if (rows != 22 || exact_words != 3253 || exact_guards != 176 ||
        symmetry_checks != 6) return 9;
    std::printf(
        "PASS upstream_gaussian rows=%zu exact_weight_bits=%zu guard_words=%zu "
        "row_major_symmetry_words=%zu invalid_contracts=%zu/%zu all_exact=true\n",
        rows, exact_words, exact_guards, symmetry_checks, invalid_contracts,
        std::size_t{16});
    return 0;
}
