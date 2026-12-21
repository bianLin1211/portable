#include "vibra/aura.hpp"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

static int fail(const std::string& message) {
    std::cerr << "FAIL " << message << "\n";
    return 1;
}

int main(int argc, char** argv) {
    if (argc != 2) return fail("usage: validate_comfort native_comfort_vectors.tsv");
    std::ifstream input(argv[1], std::ios::binary);
    if (!input) return fail("cannot open vectors");

    int comparisons = 0;
    std::string line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#' || line.rfind("capture\t", 0) == 0) continue;
        const auto first = line.find('\t');
        const auto second = line.find('\t', first + 1);
        const auto third = line.find('\t', second + 1);
        const auto fourth = line.find('\t', third + 1);
        const auto fifth = line.find('\t', fourth + 1);
        if (first == std::string::npos || second == std::string::npos ||
            third == std::string::npos || fourth == std::string::npos ||
            fifth == std::string::npos) {
            return fail("truncated native vector");
        }
        const std::string capture = line.substr(0, first);
        const int raw_count = std::stoi(line.substr(first + 1, second - first - 1));
        const long long sum = std::stoll(line.substr(second + 1, third - second - 1));
        const int nonzero = std::stoi(line.substr(third + 1, fourth - third - 1));
        const auto expected = static_cast<std::uint32_t>(
            std::stoul(line.substr(fourth + 1, fifth - fourth - 1)));
        if (raw_count != 256) return fail(capture + ": unexpected histogram length");

        std::vector<std::int32_t> histogram;
        histogram.reserve(256);
        long long parsed_sum = 0;
        int parsed_nonzero = 0;
        std::istringstream values(line.substr(fifth + 1));
        long long value = 0;
        while (values >> value) {
            if (value < 0 || value > std::numeric_limits<std::int32_t>::max()) {
                return fail(capture + ": raw count out of range");
            }
            histogram.push_back(static_cast<std::int32_t>(value));
            parsed_sum += value;
            parsed_nonzero += value != 0;
        }
        if (!values.eof() || histogram.size() != 256 || parsed_sum != sum ||
            parsed_nonzero != nonzero) {
            return fail(capture + ": malformed histogram or metadata");
        }

        const float actual = vibra::portable::comfort_normal(histogram.data(), histogram.size());
        std::uint32_t bits = 0;
        std::memcpy(&bits, &actual, sizeof(bits));
        if (bits != expected) {
            std::cerr << capture << ": actual bits " << bits << ", expected " << expected << "\n";
            return fail("native P16 mismatch");
        }
        std::cout << capture << ": raw id=123 -> P16 exact float32 bits " << bits << "\n";
        ++comparisons;
    }
    if (comparisons != 2) return fail("expected two independent native P16 captures");

    // API robustness is an explicit portable-layer contract, not a native claim.
    if (vibra::portable::comfort_normal(nullptr, 0) != 0.0f) return fail("null input");
    std::int32_t valid[4]{1, 2, 3, 4};
    if (vibra::portable::comfort_normal(valid, 0) != 0.0f ||
        vibra::portable::comfort_normal(valid, 257) != 0.0f) {
        return fail("unsupported length accepted");
    }
    std::int32_t negative[4]{1, -1, 3, 4};
    if (vibra::portable::comfort_normal(negative, 4) != 0.0f) return fail("negative count accepted");
    std::int32_t empty[256]{};
    if (vibra::portable::comfort_normal(empty, 256) != 0.0f) return fail("empty histogram");
    std::int32_t point[256]{};
    point[64] = 12;
    if (vibra::portable::comfort_normal(point, 256) != 0.0f) return fail("zero-width histogram");
    std::int32_t positive[4]{3, 8, 8, 3};
    if (!(vibra::portable::comfort_normal(positive, 4) > 0.0f)) return fail("positive score expected");

    std::cout << "PASS native_comfort: " << comparisons << " captures, exact float32 bits\n";
    return 0;
}
