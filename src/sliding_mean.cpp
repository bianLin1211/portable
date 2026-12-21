#include "vibra/sliding_mean.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace vibra::portable {

namespace {

constexpr std::uint32_t kSignBit = 0x80000000u;
constexpr std::uint32_t kNoValidResult = 0xffffffffu;

void load_word(const std::int32_t* values, std::int32_t index, std::uint32_t& word) noexcept {
    std::memcpy(&word, values + static_cast<std::size_t>(index), sizeof(word));
}

void store_word(std::int32_t* values, std::int32_t index, std::uint32_t word) noexcept {
    std::memcpy(values + static_cast<std::size_t>(index), &word, sizeof(word));
}

}  // namespace

bool centered_nonnegative_mean_i32(std::int32_t* values, std::int32_t count) noexcept {
    if (count < 0 || (count > 0 && values == nullptr)) {
        return false;
    }
    if (count == 0) {
        return true;
    }

    std::uint32_t recent[4] = {};
    std::uint32_t sum = 0;
    std::uint32_t valid = 0;
    const std::int32_t initial_end = count < 4 ? count : 4;
    for (std::int32_t index = 0; index < initial_end; ++index) {
        std::uint32_t word = 0;
        load_word(values, index, word);
        if ((word & kSignBit) == 0) {
            sum += word;
            ++valid;
        }
    }

    for (std::int32_t center = 0; center < count; ++center) {
        std::uint32_t original = 0;
        load_word(values, center, original);
        recent[static_cast<std::size_t>(center) & 3u] = original;

        std::uint32_t result = kNoValidResult;
        if (valid != 0) {
            const std::int64_t signed_sum =
                (sum & kSignBit) != 0
                    ? static_cast<std::int64_t>(sum) - (static_cast<std::int64_t>(1) << 32)
                    : static_cast<std::int64_t>(sum);
            const std::int64_t quotient =
                signed_sum / static_cast<std::int64_t>(valid);
            result = static_cast<std::uint32_t>(static_cast<std::int32_t>(quotient));
        }
        store_word(values, center, result);

        if (center >= 3) {
            const std::uint32_t leaving =
                recent[static_cast<std::size_t>(center - 3) & 3u];
            if ((leaving & kSignBit) == 0) {
                sum -= leaving;
                --valid;
            }
        }
        if (center + 4 < count) {
            std::uint32_t entering = 0;
            load_word(values, center + 4, entering);
            if ((entering & kSignBit) == 0) {
                sum += entering;
                ++valid;
            }
        }
    }
    return true;
}

}  // namespace vibra::portable
