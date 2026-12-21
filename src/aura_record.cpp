#include "vibra/aura_record.hpp"

#include <cstdint>
#include <cstring>

namespace vibra::portable {
namespace {

std::uint32_t read_u32_le(const std::uint8_t* p) noexcept {
    return
        static_cast<std::uint32_t>(p[0]) |
        (static_cast<std::uint32_t>(p[1]) << 8) |
        (static_cast<std::uint32_t>(p[2]) << 16) |
        (static_cast<std::uint32_t>(p[3]) << 24);
}

std::int32_t read_i32_le(const std::uint8_t* p) noexcept {
    const std::uint32_t u = read_u32_le(p);
    std::int32_t v = 0;
    static_assert(sizeof v == sizeof u, "32-bit int required");
    std::memcpy(&v, &u, sizeof v);
    return v;
}

float read_f32_le(const std::uint8_t* p) noexcept {
    const std::uint32_t u = read_u32_le(p);
    float v = 0.0f;
    static_assert(sizeof v == sizeof u, "binary32 float required");
    std::memcpy(&v, &u, sizeof v);
    return v;
}

}  // namespace

bool decode_native_aura_line(const std::uint8_t* record, std::size_t bytes,
                             AuraLine& output) noexcept {
    if (record == nullptr || bytes < kAuraNativeRecordBytes) {
        output = AuraLine{0, 0, 0, 0};
        return false;
    }
    output.width_left = read_i32_le(record + 96);
    output.width_right = read_i32_le(record + 100);
    output.color_left = read_i32_le(record + 72);
    output.color_right = read_i32_le(record + 76);
    return true;
}

bool decode_native_aura_row_scalars(const std::uint8_t* record, std::size_t bytes,
                                    AuraNativeRowScalars& output) noexcept {
    output = AuraNativeRowScalars{};
    if (record == nullptr || bytes < kAuraNativeRecordBytes) return false;

    for (std::size_t i = 0; i < output.int00_to_28.size(); ++i) {
        output.int00_to_28[i] = read_i32_le(record + i * 4);
    }
    output.float48 = read_f32_le(record + 48);
    output.float52 = read_f32_le(record + 52);
    for (std::size_t i = 0; i < output.int56_to_68.size(); ++i) {
        output.int56_to_68[i] = read_i32_le(record + 56 + i * 4);
    }
    output.color_left = read_i32_le(record + 72);
    output.color_right = read_i32_le(record + 76);
    output.float80 = read_f32_le(record + 80);
    output.float84 = read_f32_le(record + 84);
    output.int88_and_92[0] = read_i32_le(record + 88);
    output.int88_and_92[1] = read_i32_le(record + 92);
    output.width_left = read_i32_le(record + 96);
    output.width_right = read_i32_le(record + 100);
    return true;
}

}  // namespace vibra::portable
