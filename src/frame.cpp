#include "vibra/frame.hpp"

#include <cstring>
#include <limits>
#include <utility>

namespace vibra::portable {

std::optional<Bgr24Frame> Bgr24Frame::copy(const std::uint8_t* pixels,
                                           std::size_t byte_count,
                                           std::uint32_t width,
                                           std::uint32_t height) {
    if (pixels == nullptr || width == 0 || height == 0) return std::nullopt;

    constexpr std::size_t kMax = std::numeric_limits<std::size_t>::max();
    const std::size_t row_bytes = static_cast<std::size_t>(width) * 3u;
    if (row_bytes / 3u != static_cast<std::size_t>(width) ||
        row_bytes > kMax / static_cast<std::size_t>(height)) {
        return std::nullopt;
    }
    const std::size_t expected =
        row_bytes * static_cast<std::size_t>(height);
    if (byte_count != expected) return std::nullopt;

    std::vector<std::uint8_t> copy(pixels, pixels + byte_count);
    return Bgr24Frame(std::move(copy), width, height);
}

Bgr24Frame::Bgr24Frame(std::vector<std::uint8_t> pixels,
                       std::uint32_t width,
                       std::uint32_t height) noexcept
    : pixels_(std::move(pixels)), width_(width), height_(height) {}

std::vector<std::uint8_t> mono8_from_bgr24(const Bgr24Frame& frame) {
    const std::size_t pixel_count =
        static_cast<std::size_t>(frame.width()) * frame.height();
    std::vector<std::uint8_t> mono(pixel_count);
    const std::uint8_t* src = frame.data();
    for (std::size_t i = 0; i < pixel_count; ++i) {
        const std::uint8_t b = src[i * 3];
        const std::uint8_t g = src[i * 3 + 1];
        const std::uint8_t r = src[i * 3 + 2];
        const std::uint8_t rb_half =
            static_cast<std::uint8_t>((b > r ? b : r) / 2);
        mono[i] = g > rb_half ? g : rb_half;
    }
    return mono;
}

std::optional<std::vector<std::uint8_t>> mono8_masked_from_bgr24(
    const Bgr24Frame& frame, const std::uint8_t* mask,
    std::size_t mask_size) {
    const std::size_t pixel_count =
        static_cast<std::size_t>(frame.width()) * frame.height();
    if (mask == nullptr || mask_size != pixel_count) return std::nullopt;

    std::vector<std::uint8_t> masked(pixel_count);
    const std::uint8_t* src = frame.data();
    for (std::size_t i = 0; i < pixel_count; ++i) {
        const std::uint8_t b = src[i * 3];
        const std::uint8_t g = src[i * 3 + 1];
        const std::uint8_t r = src[i * 3 + 2];
        const std::uint8_t rb_half =
            static_cast<std::uint8_t>((b > r ? b : r) / 2);
        const std::uint8_t mono = g > rb_half ? g : rb_half;
        masked[i] = static_cast<std::uint8_t>(mono & mask[i]);
    }
    return masked;
}

bool mask_mono8_blocks32(const std::uint8_t* mono8,
                         const std::uint8_t* mask,
                         std::size_t count,
                         std::uint8_t* output,
                         std::size_t& bytes_written) noexcept {
    bytes_written = 0;
    if (mono8 == nullptr || mask == nullptr || output == nullptr) return false;
    if ((count & 16u) != 0) return false;
    const std::size_t prefix = count & ~static_cast<std::size_t>(31u);
    for (std::size_t i = 0; i < prefix; ++i) {
        output[i] = static_cast<std::uint8_t>(mono8[i] & mask[i]);
    }
    bytes_written = prefix;
    return true;
}

std::vector<float> mono_f32_from_bgr24(const Bgr24Frame& frame) {
    const std::vector<std::uint8_t> mono = mono8_from_bgr24(frame);
    std::vector<float> widened(mono.size());
    for (std::size_t i = 0; i < mono.size(); ++i) {
        widened[i] = static_cast<float>(mono[i]);
    }
    return widened;
}

bool widen_mono8_to_f32(const std::uint8_t* source,
                        std::size_t count,
                        float* output,
                        std::size_t& floats_written) noexcept {
    floats_written = 0;
    if (source == nullptr || output == nullptr) return false;
    if ((count & 3u) != 0 || count > static_cast<std::size_t>(0x7fffffff)) {
        return false;
    }
    for (std::size_t i = 0; i < count; ++i) {
        output[i] = static_cast<float>(source[i]);
    }
    floats_written = count;
    return true;
}

namespace {

std::uint32_t rounded_i32_bits(float value) noexcept {
    std::uint32_t bits = 0;
    static_assert(sizeof(bits) == sizeof(value), "binary32 layout required");
    std::memcpy(&bits, &value, sizeof(bits));
    const bool negative = (bits >> 31) != 0;
    const std::uint32_t exponent = (bits >> 23) & 0xffu;
    const std::uint32_t mantissa = bits & 0x7fffffu;

    if (exponent >= 255u) return 0x80000000u;
    if (exponent < 126u) return 0;
    if (exponent == 126u) {
        if (mantissa == 0) return 0;  // Halfway ties to even zero.
        return negative ? 0xffffffffu : 1u;
    }

    const int unbiased = static_cast<int>(exponent) - 127;
    const std::uint64_t significand = 0x800000ull | mantissa;
    std::uint64_t magnitude = 0;
    if (unbiased <= 22) {
        const unsigned shift = static_cast<unsigned>(23 - unbiased);
        magnitude = significand >> shift;
        const std::uint64_t remainder =
            significand & ((std::uint64_t{1} << shift) - 1u);
        const std::uint64_t halfway = std::uint64_t{1} << (shift - 1u);
        if (remainder > halfway ||
            (remainder == halfway && (magnitude & 1u) != 0)) {
            ++magnitude;
        }
    } else {
        if (unbiased > 30) return 0x80000000u;
        magnitude = significand << (unbiased - 23);
        if ((!negative && magnitude > 0x7fffffffull) ||
            (negative && magnitude > 0x80000000ull)) {
            return 0x80000000u;
        }
    }
    return negative ? 0u - static_cast<std::uint32_t>(magnitude)
                    : static_cast<std::uint32_t>(magnitude);
}

}  // namespace

bool narrow_f32_to_u16_low16(const float* source,
                             std::size_t count,
                             std::uint16_t* output,
                             std::size_t& words_written) noexcept {
    words_written = 0;
    if (source == nullptr || output == nullptr) return false;
    if ((count & 7u) != 0 || count > static_cast<std::size_t>(0x7fffffff)) {
        return false;
    }
    for (std::size_t i = 0; i < count; ++i) {
        output[i] = static_cast<std::uint16_t>(rounded_i32_bits(source[i]));
    }
    words_written = count;
    return true;
}

bool round_f32_to_i32_nearest_even(const float* source,
                                   std::size_t count,
                                   std::int32_t* output,
                                   std::size_t& integers_written) noexcept {
    integers_written = 0;
    if (source == nullptr || output == nullptr) return false;
    if ((count & 7u) != 0 || count > static_cast<std::size_t>(0x7fffffff)) {
        return false;
    }
    for (std::size_t i = 0; i < count; ++i) {
        const std::uint32_t bits = rounded_i32_bits(source[i]);
        std::int32_t result = 0;
        static_assert(sizeof(result) == sizeof(bits), "int32 layout required");
        std::memcpy(&result, &bits, sizeof(result));
        output[i] = result;
    }
    integers_written = count;
    return true;
}

bool accumulate_nonnegative_i16_histogram256(
    const std::int16_t* samples,
    std::size_t count,
    std::uint32_t* histogram,
    std::size_t& samples_counted) noexcept {
    samples_counted = 0;
    if (samples == nullptr || histogram == nullptr) return false;
    if (count > static_cast<std::size_t>(0x7fffffff)) return false;
    for (std::size_t i = 0; i < count; ++i) {
        if (samples[i] < 0) return false;
    }
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t bin =
            samples[i] > 255 ? 255u : static_cast<std::size_t>(samples[i]);
        ++histogram[bin];
    }
    samples_counted = count;
    return true;
}

bool replicate_mono8_to_bgr24(const std::uint8_t* mono8,
                              std::size_t count,
                              std::uint8_t* bgr24,
                              std::size_t& bytes_written) noexcept {
    bytes_written = 0;
    if (mono8 == nullptr || bgr24 == nullptr) return false;
    if (count > static_cast<std::size_t>(0x7fffffff) ||
        count > std::numeric_limits<std::size_t>::max() / 3u) {
        return false;
    }
    std::size_t destination = 0;
    for (std::size_t i = 0; i < count; ++i) {
        const std::uint8_t value = mono8[i];
        bgr24[destination] = value;
        bgr24[destination + 1] = value;
        bgr24[destination + 2] = value;
        destination += 3u;
    }
    bytes_written = destination;
    return true;
}

}  // namespace vibra::portable
