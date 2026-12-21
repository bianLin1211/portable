#include "vibra/fft_twiddles.hpp"
#include "vibra/frame_spectrum.hpp"

#include <array>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

namespace {

std::uint64_t to_bits(double value) {
    static_assert(sizeof(double) == sizeof(std::uint64_t), "binary64 expected");
    std::uint64_t result = 0;
    std::memcpy(&result, &value, sizeof(result));
    return result;
}

bool parse_hex16(const std::string& text, std::uint64_t& value) {
    if (text.size() != 16) return false;
    std::uint64_t result = 0;
    for (char ch : text) {
        unsigned digit = 0;
        if (ch >= '0' && ch <= '9') digit = static_cast<unsigned>(ch - '0');
        else if (ch >= 'a' && ch <= 'f') digit = static_cast<unsigned>(ch - 'a' + 10);
        else return false;
        result = (result << 4) | digit;
    }
    value = result;
    return true;
}

int fail(const std::string& message) {
    std::cerr << "FAIL " << message << '\n';
    return 1;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: validate_fft_twiddles native_fft_twiddles.tsv\n";
        return 2;
    }
    std::ifstream input(argv[1]);
    if (!input) return fail("cannot open native FFT coefficient table");

    constexpr std::size_t kHalf = vibra::portable::kFrameSpectrumLength / 2;
    const vibra::portable::FftTwiddles128& table =
        vibra::portable::observed_fft_twiddles_128();
    if (&table != &vibra::portable::observed_fft_twiddles_128()) {
        return fail("coefficient table does not have stable address");
    }

    std::array<bool, kHalf> cosine_seen{};
    std::array<bool, kHalf> sine_seen{};
    std::size_t rows = 0;
    std::size_t exact = 0;
    std::string line;
    while (std::getline(input, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream fields(line);
        std::size_t index = kHalf;
        std::string cosine_hex;
        std::string sine_hex;
        if (!(fields >> index >> cosine_hex >> sine_hex) || index >= kHalf) {
            return fail("invalid twiddle row");
        }
        std::uint64_t cosine_bits = 0;
        std::uint64_t sine_bits = 0;
        std::string trailing;
        if (!parse_hex16(cosine_hex, cosine_bits) ||
            !parse_hex16(sine_hex, sine_bits) || (fields >> trailing)) {
            return fail("invalid binary64 bits");
        }
        if (cosine_seen[index] || sine_seen[index]) return fail("duplicate coefficient index");
        cosine_seen[index] = true;
        sine_seen[index] = true;
        ++rows;
        if (to_bits(table.cosine[index]) == cosine_bits) ++exact;
        else return fail("cosine mismatch at index " + std::to_string(index));
        if (to_bits(table.sine[index]) == sine_bits) ++exact;
        else return fail("sine mismatch at index " + std::to_string(index));
    }
    if (rows != kHalf) return fail("unexpected coefficient count");
    for (std::size_t k = 0; k < kHalf; ++k) {
        if (!cosine_seen[k] || !sine_seen[k]) return fail("missing coefficient index");
    }
    if (to_bits(table.sine[0]) != 0x8000000000000000ULL) {
        return fail("negative zero was not preserved");
    }
    std::cout << "PASS native_fft_twiddles coefficients=" << rows * 2
              << " exact_binary64=" << exact << " negative_zero_preserved=true"
              << " fixed_table=true\n";
    return 0;
}
