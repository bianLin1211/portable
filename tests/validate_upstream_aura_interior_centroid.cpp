#include "vibra/aura_interior_centroid.hpp"

#include <charconv>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <set>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace {

constexpr const char* kHeader =
    "case\tstride_words\tsource_width\tout_mode\tinput_hex\treturned\t"
    "out_bits\tguard_ok";
constexpr std::size_t kRows = 48;
constexpr std::size_t kFirstColumn = 3;
constexpr std::size_t kLastColumn = 56;
constexpr std::size_t kGuardWords = 16;
constexpr std::uint32_t kGridGuard = 0xA5A5A55Au;
constexpr std::uint32_t kOutSentinelBits = 0xA5A5A55Au;
constexpr std::int32_t kRoundedSentinel = 0x11223344;

std::uint32_t bits_of(std::int32_t value) noexcept {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

std::int32_t signed_from_bits(std::uint32_t bits) noexcept {
    std::int32_t value = 0;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

bool parse_int32_decimal(const std::string& text, std::int32_t& value) {
    if (text.empty()) return false;
    std::int64_t wide = 0;
    const auto parsed =
        std::from_chars(text.data(), text.data() + text.size(), wide, 10);
    if (parsed.ec != std::errc() || parsed.ptr != text.data() + text.size() ||
        wide < std::numeric_limits<std::int32_t>::min() ||
        wide > std::numeric_limits<std::int32_t>::max()) {
        return false;
    }
    value = static_cast<std::int32_t>(wide);
    return true;
}

bool parse_size_decimal(const std::string& text, std::size_t& value) {
    if (text.empty() || text.front() == '-') return false;
    std::uint64_t wide = 0;
    const auto parsed =
        std::from_chars(text.data(), text.data() + text.size(), wide, 10);
    if (parsed.ec != std::errc() || parsed.ptr != text.data() + text.size() ||
        wide > std::numeric_limits<std::size_t>::max()) {
        return false;
    }
    value = static_cast<std::size_t>(wide);
    return true;
}

bool lower_hex_nibble(char character, std::uint8_t& value) {
    if (character >= '0' && character <= '9') {
        value = static_cast<std::uint8_t>(character - '0');
        return true;
    }
    if (character >= 'a' && character <= 'f') {
        value = static_cast<std::uint8_t>(character - 'a' + 10);
        return true;
    }
    return false;
}

bool parse_hex32(const std::string& text, std::uint32_t& value) {
    if (text.size() != 8) return false;
    std::uint32_t result = 0;
    for (const char character : text) {
        std::uint8_t nibble = 0;
        if (!lower_hex_nibble(character, nibble)) return false;
        result = (result << 4) | nibble;
    }
    value = result;
    return true;
}

std::vector<std::string_view> split_fields(std::string_view line) {
    std::vector<std::string_view> fields;
    std::size_t begin = 0;
    for (;;) {
        const std::size_t separator = line.find('\t', begin);
        if (separator == std::string_view::npos) {
            fields.push_back(line.substr(begin));
            return fields;
        }
        fields.push_back(line.substr(begin, separator - begin));
        begin = separator + 1;
    }
}

void fill_pattern(std::vector<std::uint32_t>& grid, std::size_t stride) {
    for (std::size_t row = 0; row < kRows; ++row) {
        for (std::size_t column = 0; column < stride; ++column) {
            grid[row * stride + column] =
                static_cast<std::uint32_t>((row + 1) * 131 + column * 73 + 19);
        }
    }
}

std::vector<std::uint32_t> guarded_grid(std::size_t stride) {
    std::vector<std::uint32_t> grid(kRows * stride + kGuardWords, kGridGuard);
    fill_pattern(grid, stride);
    return grid;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: validate_upstream_aura_interior_centroid TESTDATA_DIR\n";
        return 1;
    }
    try {
        const std::string supplied(argv[1]);
        std::ifstream input(supplied, std::ios::binary);
        std::string line;
        bool have_header = static_cast<bool>(std::getline(input, line));
        if (!have_header) {
            input.close();
            input.clear();
            input.open(supplied + "/native_aura_interior_centroid_vectors.tsv",
                       std::ios::binary);
            have_header = static_cast<bool>(std::getline(input, line));
        }
        if (!input) return 2;
        if (!have_header) return 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line != kHeader || line.find('\r') != std::string::npos) {
            std::cerr << "FAIL upstream_aura_interior_centroid bad header\n";
            return 1;
        }

        std::unordered_set<std::string> names;
        std::set<std::int32_t> widths;
        std::set<std::size_t> strides;
        std::size_t rows = 0;
        std::size_t ptr_calls = 0;
        std::size_t null_calls = 0;
        std::size_t zero_count_cases = 0;
        std::size_t nonzero_count_cases = 0;
        std::size_t exact_rounded = 0;
        std::size_t exact_scaled = 0;
        std::size_t null_sentinels = 0;
        std::size_t preserved_words = 0;
        std::size_t checked_guards = 0;
        std::uint64_t max_count = 0;
        std::uint64_t max_sum = 0;
        bool ok = true;
        while (std::getline(input, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.find('\r') != std::string::npos) {
                std::cerr << "FAIL upstream_aura_interior_centroid stray carriage return\n";
                return 1;
            }
            const std::vector<std::string_view> fields = split_fields(line);
            if (fields.size() != 8) {
                std::cerr << "FAIL upstream_aura_interior_centroid column count row "
                          << rows << "\n";
                return 1;
            }
            const std::string name(fields[0]);
            std::size_t stride = 0;
            std::int32_t width = 0;
            std::int32_t returned = 0;
            std::uint32_t expected_out_bits = 0;
            if (name.empty() || !names.insert(name).second ||
                !parse_size_decimal(std::string(fields[1]), stride) ||
                !parse_int32_decimal(std::string(fields[2]), width) ||
                !parse_int32_decimal(std::string(fields[5]), returned) ||
                !parse_hex32(std::string(fields[6]), expected_out_bits) ||
                fields[3] != "ptr" && fields[3] != "null" ||
                fields[7] != "1" || width < 0 || stride < 57 ||
                stride > static_cast<std::size_t>(
                             std::numeric_limits<std::int32_t>::max())) {
                std::cerr << "FAIL upstream_aura_interior_centroid malformed scalar row "
                          << rows << "\n";
                return 1;
            }
            const std::string grid_hex(fields[4]);
            if (grid_hex.size() != kRows * stride * 8u) {
                std::cerr << "FAIL upstream_aura_interior_centroid grid hex size "
                          << name << "\n";
                return 1;
            }
            const std::size_t word_count = kRows * stride;
            std::vector<std::uint32_t> grid(word_count + kGuardWords, kGridGuard);
            for (std::size_t word = 0; word < word_count; ++word) {
                std::uint32_t value = 0;
                for (std::size_t byte = 0; byte < 4; ++byte) {
                    std::uint8_t high = 0;
                    std::uint8_t low = 0;
                    if (!lower_hex_nibble(grid_hex[word * 8 + byte * 2], high) ||
                        !lower_hex_nibble(grid_hex[word * 8 + byte * 2 + 1], low)) {
                        std::cerr << "FAIL upstream_aura_interior_centroid grid hex digit "
                                  << name << "\n";
                        return 1;
                    }
                    value |= static_cast<std::uint32_t>((high << 4) | low) << (byte * 8);
                }
                grid[word] = value;
            }
            const std::vector<std::uint32_t> original = grid;

            std::uint64_t count = 0;
            std::uint64_t sum = 0;
            for (std::size_t row = 0; row < kRows; ++row) {
                for (std::size_t column = kFirstColumn; column <= kLastColumn; ++column) {
                    if (original[row * stride + column] != 0u) {
                        ++count;
                        sum += column;
                    }
                }
            }
            const std::uint64_t formula_rounded =
                count == 0 ? 0 : (sum + count / 2) / count;
            if (returned < 0 || static_cast<std::uint64_t>(returned) != formula_rounded) {
                std::cerr << "FAIL upstream_aura_interior_centroid fixture algebra "
                          << name << "\n";
                return 1;
            }
            if (count == 0) {
                ++zero_count_cases;
            } else {
                ++nonzero_count_cases;
            }
            max_count = count > max_count ? count : max_count;
            max_sum = sum > max_sum ? sum : max_sum;

            const bool use_pointer = fields[3] == "ptr";
            std::int32_t rounded = kRoundedSentinel;
            std::int32_t scaled = signed_from_bits(kOutSentinelBits);
            std::int32_t* const scaled_pointer = use_pointer ? &scaled : nullptr;
            const bool call_ok = vibra::portable::aura_interior_column_centroid_u32(
                grid.data(), stride, width, &rounded, scaled_pointer);
            if (!call_ok || rounded != returned) {
                std::cerr << "FAIL upstream_aura_interior_centroid call/returned " << name
                          << " ok=" << call_ok << " got=" << rounded
                          << " expected=" << returned << "\n";
                ok = false;
            } else {
                ++exact_rounded;
            }
            if (use_pointer) {
                if (bits_of(scaled) != expected_out_bits) {
                    std::cerr << "FAIL upstream_aura_interior_centroid scaled output " << name
                              << " got=0x" << std::hex << bits_of(scaled)
                              << " expected=0x" << expected_out_bits << std::dec << "\n";
                    ok = false;
                } else {
                    ++exact_scaled;
                }
            } else {
                if (bits_of(scaled) != kOutSentinelBits) {
                    std::cerr << "FAIL upstream_aura_interior_centroid null output written "
                              << name << "\n";
                    ok = false;
                } else {
                    ++null_sentinels;
                }
            }
            if (grid != original) {
                std::cerr << "FAIL upstream_aura_interior_centroid input or trailing guard modified "
                          << name << "\n";
                ok = false;
            } else {
                preserved_words += word_count;
                checked_guards += kGuardWords;
            }
            if (use_pointer) {
                ++ptr_calls;
            } else {
                ++null_calls;
            }
            widths.insert(width);
            strides.insert(stride);
            ++rows;
        }

        if (rows != 31 || ptr_calls != 27 || null_calls != 4 ||
            zero_count_cases != 2 || nonzero_count_cases != 29 ||
            exact_rounded != 31 || exact_scaled != 27 || null_sentinels != 4 ||
            widths.size() != 13 || strides.size() != 9 ||
            preserved_words != 94992 || checked_guards != 496 ||
            max_count != 2592 || max_sum != 76464) {
            std::cerr << "FAIL upstream_aura_interior_centroid unexpected native totals\n";
            ok = false;
        }

        constexpr std::size_t kStride = 60;
        const std::size_t kWords = kRows * kStride;
        std::vector<std::uint32_t> full = guarded_grid(kStride);
        const std::vector<std::uint32_t> full_original = full;
        std::vector<std::uint32_t> empty_interior(kWords + kGuardWords, 0u);
        for (std::size_t row = 0; row < kRows; ++row) {
            for (std::size_t column = 0; column < kStride; ++column) {
                if (column < kFirstColumn || column > kLastColumn) {
                    empty_interior[row * kStride + column] =
                        0xF0F0F0F0u + static_cast<std::uint32_t>(column);
                }
            }
        }

        std::size_t invalid_passed = 0;
        std::size_t invalid_total = 0;
        const auto expect_rejected = [&](const char* label, bool call_result,
                                         std::int32_t r, std::int32_t s) {
            ++invalid_total;
            if (!call_result && r == kRoundedSentinel && bits_of(s) == kOutSentinelBits) {
                ++invalid_passed;
            } else {
                std::cerr << "FAIL upstream_aura_interior_centroid invalid contract "
                          << label << " result=" << call_result << "\n";
                ok = false;
            }
        };
        std::int32_t r = kRoundedSentinel;
        std::int32_t s = signed_from_bits(kOutSentinelBits);
        expect_rejected("null_rounded",
            vibra::portable::aura_interior_column_centroid_u32(full.data(), kStride, 640, nullptr, &s), r, s);
        r = kRoundedSentinel; s = signed_from_bits(kOutSentinelBits);
        expect_rejected("null_grid",
            vibra::portable::aura_interior_column_centroid_u32(nullptr, kStride, 640, &r, &s), r, s);
        r = kRoundedSentinel; s = signed_from_bits(kOutSentinelBits);
        expect_rejected("null_both_outputs",
            vibra::portable::aura_interior_column_centroid_u32(full.data(), kStride, 640, nullptr, nullptr), r, s);
        r = kRoundedSentinel; s = signed_from_bits(kOutSentinelBits);
        expect_rejected("negative_width",
            vibra::portable::aura_interior_column_centroid_u32(full.data(), kStride, -1, &r, &s), r, s);
        r = kRoundedSentinel; s = signed_from_bits(kOutSentinelBits);
        expect_rejected("negative_width_null_scaled",
            vibra::portable::aura_interior_column_centroid_u32(full.data(), kStride, -1, &r, nullptr), r, s);
        r = kRoundedSentinel; s = signed_from_bits(kOutSentinelBits);
        expect_rejected("stride_zero",
            vibra::portable::aura_interior_column_centroid_u32(full.data(), 0, 640, &r, &s), r, s);
        r = kRoundedSentinel; s = signed_from_bits(kOutSentinelBits);
        expect_rejected("stride_56",
            vibra::portable::aura_interior_column_centroid_u32(full.data(), 56, 640, &r, &s), r, s);
        r = kRoundedSentinel; s = signed_from_bits(kOutSentinelBits);
        expect_rejected("stride_over_int32",
            vibra::portable::aura_interior_column_centroid_u32(full.data(),
                static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) + 1u, 640, &r, &s), r, s);
        r = kRoundedSentinel; s = signed_from_bits(kOutSentinelBits);
        expect_rejected("stride_size_max",
            vibra::portable::aura_interior_column_centroid_u32(full.data(), std::numeric_limits<std::size_t>::max(), 640, &r, &s), r, s);
        r = kRoundedSentinel; s = signed_from_bits(kOutSentinelBits);
        expect_rejected("product_overflow",
            vibra::portable::aura_interior_column_centroid_u32(full.data(), kStride, std::numeric_limits<std::int32_t>::max(), &r, &s), r, s);
        r = kRoundedSentinel; s = signed_from_bits(kOutSentinelBits);
        expect_rejected("product_just_over_int32",
            vibra::portable::aura_interior_column_centroid_u32(full.data(), kStride, 28085, &r, &s), r, s);
        r = kRoundedSentinel; s = signed_from_bits(kOutSentinelBits);
        expect_rejected("same_output_pointer",
            vibra::portable::aura_interior_column_centroid_u32(full.data(), kStride, 640, &r, &r), r, s);
        auto reject_grid_alias = [&](const char* label, bool alias_rounded, bool alias_scaled) {
            std::vector<std::uint32_t> grid = guarded_grid(kStride);
            const std::vector<std::uint32_t> original_grid = grid;
            std::int32_t outside_rounded = kRoundedSentinel;
            std::int32_t outside_scaled = signed_from_bits(kOutSentinelBits);
            std::int32_t* const rp = alias_rounded
                ? reinterpret_cast<std::int32_t*>(&grid[57])
                : &outside_rounded;
            std::int32_t* const sp = alias_scaled
                ? reinterpret_cast<std::int32_t*>(&grid[58])
                : &outside_scaled;
            const bool result = vibra::portable::aura_interior_column_centroid_u32(
                grid.data(), kStride, 640, rp, sp);
            ++invalid_total;
            const bool untouched = grid == original_grid &&
                outside_rounded == kRoundedSentinel &&
                bits_of(outside_scaled) == kOutSentinelBits;
            if (!result && untouched) {
                ++invalid_passed;
            } else {
                std::cerr << "FAIL upstream_aura_interior_centroid alias contract " << label << "\n";
                ok = false;
            }
        };
        reject_grid_alias("rounded_alias_padding", true, false);
        reject_grid_alias("scaled_alias_padding", false, true);
        reject_grid_alias("rounded_alias_data", true, false);
        reject_grid_alias("scaled_alias_data", false, true);
        if (full != full_original) {
            std::cerr << "FAIL upstream_aura_interior_centroid alias tests polluted source fixture\n";
            ok = false;
        }

        std::size_t algebra_passed = 0;
        std::size_t algebra_total = 0;
        const auto expect_success = [&](const char* label,
            const std::vector<std::uint32_t>& input, std::size_t stride,
            std::int32_t width, std::int32_t* scaled, bool use_scaled,
            std::int32_t expected_rounded, std::int32_t expected_scaled) {
            ++algebra_total;
            const std::vector<std::uint32_t> before = input;
            std::int32_t rounded = kRoundedSentinel;
            const bool result = vibra::portable::aura_interior_column_centroid_u32(
                input.data(), stride, width, &rounded, use_scaled ? scaled : nullptr);
            const bool scaled_ok = use_scaled
                ? bits_of(*scaled) == bits_of(expected_scaled)
                : bits_of(*scaled) == kOutSentinelBits;
            if (result && rounded == expected_rounded && scaled_ok && input == before) {
                ++algebra_passed;
            } else {
                std::cerr << "FAIL upstream_aura_interior_centroid algebra case " << label << "\n";
                ok = false;
            }
        };

        std::int32_t algebra_scaled = signed_from_bits(kOutSentinelBits);
        expect_success("zero_interior_ignores_border_padding_and_max_width",
            empty_interior, kStride, std::numeric_limits<std::int32_t>::max(),
            &algebra_scaled, true, 0, 0);
        std::vector<std::uint32_t> weighted_cells = empty_interior;
        weighted_cells[0 * kStride + 3] = 7u;
        weighted_cells[47 * kStride + 4] = 1u;
        weighted_cells[27 * kStride + 5] = 0xFFFFFFFFu;
        algebra_scaled = signed_from_bits(kOutSentinelBits);
        expect_success("weighted_odd_count_and_width119",
            weighted_cells, kStride, 119, &algebra_scaled, true, 4, 7);
        std::vector<std::uint32_t> signed_cells(kWords + kGuardWords, 0u);
        signed_cells[1 * kStride + kLastColumn] = 0x80000000u;
        signed_cells[2 * kStride + kFirstColumn] = 0xFFFFFFFFu;
        algebra_scaled = signed_from_bits(kOutSentinelBits);
        expect_success("signed_negative_bit_patterns_are_nonzero",
            signed_cells, kStride, 120, &algebra_scaled, true, 30, 60);
        algebra_scaled = signed_from_bits(kOutSentinelBits);
        expect_success("null_scaled_accepts_max_width",
            full, kStride, std::numeric_limits<std::int32_t>::max(),
            &algebra_scaled, false, 30, 0);
        algebra_scaled = signed_from_bits(kOutSentinelBits);
        expect_success("largest_width_without_product_overflow",
            full, kStride, 28084, &algebra_scaled, true, 30, 14041);
        algebra_scaled = signed_from_bits(kOutSentinelBits);
        expect_success("zero_count_writes_zero_and_no_scaled",
            empty_interior, kStride, 0, &algebra_scaled, false, 0, 0);
        if (!empty_interior.empty() && empty_interior[0] != 0xF0F0F0F0u) {
            // The fixture must keep nonzero values in its ignored border.
            std::cerr << "FAIL upstream_aura_interior_centroid empty-interior fixture\n";
            ok = false;
        }

        if (!ok || invalid_total != 16 || invalid_passed != 16 ||
            algebra_total != 6 || algebra_passed != 6) {
            std::cerr << "FAIL upstream_aura_interior_centroid overall invalid_passed="
                      << invalid_passed << "/" << invalid_total << " algebra_passed="
                      << algebra_passed << "/" << algebra_total << "\n";
            return 1;
        }
        std::cout << "PASS upstream_aura_interior_centroid rows=" << rows
                  << " ptr_calls=" << ptr_calls << " null_calls=" << null_calls
                  << " zero_count_cases=" << zero_count_cases
                  << " nonzero_count_cases=" << nonzero_count_cases
                  << " exact_rounded_outputs=" << exact_rounded
                  << " exact_scaled_outputs=" << exact_scaled
                  << " null_sentinels_preserved=" << null_sentinels
                  << " distinct_widths=" << widths.size()
                  << " distinct_strides=" << strides.size()
                  << " input_words_preserved=" << preserved_words
                  << " trailing_guard_words=" << checked_guards
                  << " invalid_contracts=" << invalid_passed << "/" << invalid_total
                  << " algebra_cases=" << algebra_passed << "/" << algebra_total
                  << " all_exact=true\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL upstream_aura_interior_centroid exception: " << error.what() << "\n";
        return 1;
    }
}
