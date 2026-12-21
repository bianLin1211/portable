#include <vibra/shape_response.hpp>

#include <cmath>
#include <cstring>
#include <limits>

namespace vibra {
namespace {

static_assert(sizeof(double) == 8, "native arithmetic uses binary64");
static_assert(std::numeric_limits<double>::is_iec559,
              "native arithmetic assumes IEC 559 binary64");

std::int32_t signed_from_bits(std::uint32_t bits) noexcept {
    std::int32_t result;
    std::memcpy(&result, &bits, sizeof(result));
    return result;
}

std::int32_t wrap_neg(std::int32_t value) noexcept {
    return signed_from_bits(0u - static_cast<std::uint32_t>(value));
}

std::int32_t wrapped_abs(std::int32_t value) noexcept {
    const std::uint32_t bits = static_cast<std::uint32_t>(value);
    const std::uint32_t magnitude =
        (bits >> 31) != 0u ? 0u - bits : bits;
    return signed_from_bits(magnitude);
}

int round_away_from_zero(double value) noexcept {
    const double shifted = value >= 0.0 ? value + 0.5 : value - 0.5;
    // Match cvttsd2si: non-finite or out-of-range inputs yield the indefinite
    // integer. Only mode 1 can reach this for an int32 input, when exponential
    // growth exceeds INT32_MAX or overflows to +infinity.
    if (!(shifted > -2147483649.0 && shifted < 2147483648.0))
        return signed_from_bits(0x80000000u);
    return static_cast<int>(shifted);
}

}  // namespace

std::int32_t shape_response_value(std::int32_t input,
                                  std::int32_t mode) noexcept {
    switch (mode) {
        case 1: {
            const double argument =
                static_cast<double>(wrap_neg(input)) / 10.0;
            return round_away_from_zero(std::exp(argument) * 1000.0);
        }
        case 2: {
            const double scaled = static_cast<double>(input) / 10.0;
            const double square = scaled * scaled;
            return round_away_from_zero(std::exp(-square) * 1000.0);
        }
        case 3:
            return 1;
        case 4:
            return wrapped_abs(input) == 25 ? 1000 : 0;
        case 5: {
            if (wrapped_abs(input) > 100) return 0;
            constexpr double kPi = 3.141592653589793238462643383279502884;
            const double phase = static_cast<double>(input) * kPi / 100.0;
            return round_away_from_zero(std::fabs(std::sin(phase)) * 1000.0);
        }
        default:
            return 0;
    }
}

bool fill_shape_response(std::int32_t* output, std::size_t count,
                         std::int32_t mode, bool centered) noexcept {
    if (output == nullptr ||
        count > static_cast<std::size_t>(
                    std::numeric_limits<std::int32_t>::max())) {
        return false;
    }
    if (count == 0) return true;
    const std::int32_t center =
        -static_cast<std::int32_t>(count / static_cast<std::size_t>(2));
    for (std::size_t i = 0; i < count; ++i) {
        const std::int32_t index = static_cast<std::int32_t>(i);
        const std::int32_t input =
            centered ? wrapped_abs(center + index) : index;
        output[i] = shape_response_value(input, mode);
    }
    return true;
}

}  // namespace vibra
