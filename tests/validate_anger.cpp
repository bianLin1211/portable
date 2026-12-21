#include "vibra/aura.hpp"

#include <cmath>
#include <cstdint>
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
    if (argc != 2) return fail("usage: validate_anger native_anger_vectors.tsv");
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

        const float actual = vibra::portable::anger(histogram.data(), histogram.size());
        std::uint32_t bits = 0;
        std::memcpy(&bits, &actual, sizeof(bits));
        if (bits != expected) {
            std::cerr << capture << ": actual bits " << bits << ", expected " << expected << "\n";
            return fail("native P7 mismatch");
        }
        std::cout << capture << ": raw id=123 -> P7 exact float32 bits " << bits << "\n";
        ++comparisons;
    }
    if (comparisons != 2) return fail("expected two independent native P7 captures");

    if (vibra::portable::anger(nullptr, 256) != 0.0f ||
        vibra::portable::anger(nullptr, 0) != 0.0f) return fail("null input");
    std::int32_t valid[2]{1, 2};
    if (vibra::portable::anger(valid, 0) != 0.0f ||
        vibra::portable::anger(valid, 1) != 0.0f ||
        vibra::portable::anger(valid, 257) != 0.0f) return fail("unsupported length accepted");
    std::int32_t negative[2]{1, -1};
    if (vibra::portable::anger(negative, 2) != 0.0f) return fail("negative count accepted");
    std::int32_t bin_zero_only[256]{};
    bin_zero_only[0] = 1000;
    if (vibra::portable::anger(bin_zero_only, 256) != 0.0f) return fail("bin zero must be ignored");
    std::int32_t point[256]{};
    point[26] = 1000;
    if (vibra::portable::anger(point, 256) != 26.0f / 512.0f) return fail("point mass");

    // Ties choose the first modal bin. Mean = (3*10 + 3*20 + 3) / 6 = 15.
    std::int32_t tie[32]{};
    tie[10] = 3;
    tie[20] = 3;
    const float expected = (10.0f + 4.0f * std::sqrt(25.0f)) / 512.0f;
    if (vibra::portable::anger(tie, 32) != expected) return fail("mode tie or variance");

    std::cout << "PASS native_anger: " << comparisons << " captures, exact float32 bits\n";
    return 0;
}
