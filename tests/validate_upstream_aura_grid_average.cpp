#include "vibra/grid_average.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <limits>
#include <set>
#include <string>
#include <vector>

namespace {

using vibra::portable::scaled_block_mean_u16_48x60;

constexpr std::size_t kRows = 48;
constexpr std::size_t kColumns = 60;
constexpr std::size_t kGridWords = kRows * kColumns;
constexpr std::size_t kTrailingWords = 16;
constexpr std::uint32_t kGuard = 0xA5A5A55Au;

bool decode_lower_hex(const std::string& text, std::vector<std::uint8_t>& bytes) {
    if ((text.size() & 1u) != 0) return false;
    bytes.clear();
    bytes.reserve(text.size() / 2);
    auto nibble = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        return -1;
    };
    for (std::size_t i = 0; i < text.size(); i += 2) {
        const int hi = nibble(text[i]);
        const int lo = nibble(text[i + 1]);
        if (hi < 0 || lo < 0) return false;
        bytes.push_back(static_cast<std::uint8_t>((hi << 4) | lo));
    }
    return true;
}

std::uint16_t load_le16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>(
        static_cast<std::uint16_t>(p[0]) |
        static_cast<std::uint16_t>(static_cast<std::uint16_t>(p[1]) << 8));
}

std::uint32_t load_le32(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) |
           (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[3]) << 24);
}

bool parse_canonical_positive(const std::string& text, std::int32_t& value) {
    if (text.empty() || text[0] == '0') return false;
    std::size_t parsed = 0;
    unsigned long long number = 0;
    try {
        number = std::stoull(text, &parsed, 10);
    } catch (const std::exception&) {
        return false;
    }
    if (parsed != text.size() ||
        number > static_cast<unsigned long long>(
                     std::numeric_limits<std::int32_t>::max())) {
        return false;
    }
    value = static_cast<std::int32_t>(number);
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: validate_upstream_aura_grid_average TESTDATA_DIR\n";
        return 64;
    }
    std::ifstream input_file(
        std::string(argv[1]) + "/native_aura_grid_average_vectors.tsv",
        std::ios::binary);
    if (!input_file) {
        std::cerr << "cannot open native_aura_grid_average_vectors.tsv\n";
        return 2;
    }
    const std::string header = "case\twidth\theight\tinput_hex\toutput_hex";
    std::string line;
    if (!std::getline(input_file, line)) return 1;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line != header) {
        std::cerr << "unexpected frozen vector header\n";
        return 1;
    }

    std::set<std::string> names;
    std::set<std::int32_t> widths;
    std::set<std::int32_t> heights;
    std::size_t checked_output_words = 0;
    std::size_t input_words_preserved = 0;
    std::size_t guard_words_preserved = 0;
    std::size_t zero_area_cells = 0;
    std::size_t numerator_wrap_cells = 0;
    std::size_t nonzero_output_words = 0;
    while (std::getline(input_file, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        std::vector<std::string> fields;
        std::size_t start = 0;
        while (true) {
            const std::size_t tab = line.find('\t', start);
            if (tab == std::string::npos) {
                fields.push_back(line.substr(start));
                break;
            }
            fields.push_back(line.substr(start, tab - start));
            start = tab + 1;
        }
        if (fields.size() != 5 || fields[0].empty()) {
            std::cerr << "malformed frozen vector row\n";
            return 1;
        }
        const std::string& name = fields[0];
        std::int32_t width = 0;
        std::int32_t height = 0;
        if (!names.insert(name).second ||
            !parse_canonical_positive(fields[1], width) ||
            !parse_canonical_positive(fields[2], height)) {
            std::cerr << name << ": duplicate case or invalid geometry\n";
            return 1;
        }
        const std::uint64_t pixels =
            static_cast<std::uint64_t>(width) * static_cast<std::uint64_t>(height);
        if (pixels > static_cast<std::uint64_t>(
                         std::numeric_limits<std::int32_t>::max())) {
            std::cerr << name << ": captured geometry outside signed index domain\n";
            return 1;
        }

        std::vector<std::uint8_t> input_bytes;
        std::vector<std::uint8_t> actual_bytes;
        if (!decode_lower_hex(fields[3], input_bytes) ||
            !decode_lower_hex(fields[4], actual_bytes) ||
            input_bytes.size() != pixels * 2 ||
            actual_bytes.size() != kGridWords * 4) {
            std::cerr << name << ": invalid frozen hex or byte count\n";
            return 1;
        }
        std::vector<std::uint16_t> native_input(static_cast<std::size_t>(pixels));
        for (std::size_t i = 0; i < native_input.size(); ++i) {
            native_input[i] = load_le16(input_bytes.data() + i * 2);
        }
        std::vector<std::uint32_t> native_output(kGridWords);
        for (std::size_t i = 0; i < native_output.size(); ++i) {
            native_output[i] = load_le32(actual_bytes.data() + i * 4);
        }
        const std::vector<std::uint16_t> input_copy = native_input;
        std::vector<std::uint32_t> portable_output(kGridWords + kTrailingWords,
                                                   kGuard);
        if (!scaled_block_mean_u16_48x60(native_input.data(), width, height,
                                         portable_output.data())) {
            std::cerr << name << ": valid call rejected\n";
            return 1;
        }
        if (native_input != input_copy) {
            std::cerr << name << ": portable call changed input\n";
            return 1;
        }
        input_words_preserved += native_input.size();
        widths.insert(width);
        heights.insert(height);

        const std::size_t w = static_cast<std::size_t>(width);
        const std::size_t h = static_cast<std::size_t>(height);
        for (std::size_t grid_row = 0; grid_row < kRows; ++grid_row) {
            const std::size_t row_begin = grid_row * h / kRows;
            const std::size_t row_end = (grid_row + 1) * h / kRows;
            for (std::size_t grid_column = 0; grid_column < kColumns;
                 ++grid_column) {
                const std::size_t column_begin = grid_column * w / kColumns;
                const std::size_t column_end = (grid_column + 1) * w / kColumns;
                const std::size_t area =
                    (row_end - row_begin) * (column_end - column_begin);
                const std::size_t output_index =
                    grid_row * kColumns + grid_column;
                std::uint32_t expected = 0;
                if (area == 0) {
                    ++zero_area_cells;
                } else {
                    std::uint64_t sum = 0;
                    for (std::size_t image_row = row_begin; image_row < row_end;
                         ++image_row) {
                        const std::size_t base = image_row * w + column_begin;
                        for (std::size_t x = column_begin; x < column_end; ++x) {
                            sum += native_input[base + x - column_begin];
                        }
                    }
                    if (sum > std::numeric_limits<std::uint32_t>::max()) {
                        std::cerr << name << ": captured cell sum beyond uint32\n";
                        return 1;
                    }
                    const std::uint64_t numerator = sum * 255u;
                    if (numerator > std::numeric_limits<std::uint32_t>::max()) {
                        ++numerator_wrap_cells;
                    }
                    expected = static_cast<std::uint32_t>(numerator) /
                               static_cast<std::uint32_t>(area);
                }
                if (native_output[output_index] != expected) {
                    std::cerr << name << ": frozen native cell differs at "
                              << output_index << "\n";
                    return 1;
                }
                if (portable_output[output_index] != native_output[output_index]) {
                    std::cerr << name << ": portable mismatch at output word "
                              << output_index << " expected="
                              << native_output[output_index] << " actual="
                              << portable_output[output_index] << "\n";
                    return 1;
                }
                if (native_output[output_index] != 0) ++nonzero_output_words;
            }
        }
        for (std::size_t i = kGridWords; i < portable_output.size(); ++i) {
            if (portable_output[i] != kGuard) {
                std::cerr << name << ": portable trailing output overwrite\n";
                return 1;
            }
            ++guard_words_preserved;
        }
        checked_output_words += kGridWords;
    }
    if (checked_output_words != 57600 || names.size() != 20) {
        std::cerr << "expected 20 captured grids\n";
        return 1;
    }

    constexpr std::size_t kInvalidContracts = 10;
    std::size_t invalid_contracts = 0;
    std::array<std::uint16_t, 16> dummy_input{};
    std::vector<std::uint32_t> sentinel(kGridWords + kTrailingWords, kGuard);
    const std::vector<std::uint32_t> sentinel_before = sentinel;
    auto rejected_preserving_output = [&](const std::uint16_t* in_pointer,
                                          std::int32_t in_width,
                                          std::int32_t in_height) -> bool {
        if (scaled_block_mean_u16_48x60(in_pointer, in_width, in_height,
                                        sentinel.data()) ||
            sentinel != sentinel_before) {
            return false;
        }
        ++invalid_contracts;
        return true;
    };
    if (!rejected_preserving_output(nullptr, 1, 1) ||
        !rejected_preserving_output(dummy_input.data(), 0, 1) ||
        !rejected_preserving_output(dummy_input.data(), -1, 1) ||
        !rejected_preserving_output(dummy_input.data(), 1, 0) ||
        !rejected_preserving_output(dummy_input.data(), 1, -2) ||
        !rejected_preserving_output(dummy_input.data(),
                                    std::numeric_limits<std::int32_t>::max(), 2) ||
        !rejected_preserving_output(dummy_input.data(),
                                    std::numeric_limits<std::int32_t>::max(), 1) ||
        !rejected_preserving_output(dummy_input.data(), 20000, 10000)) {
        std::cerr << "invalid argument contract failed\n";
        return 1;
    }
    if (scaled_block_mean_u16_48x60(dummy_input.data(), 1, 1, nullptr)) {
        std::cerr << "null output was accepted\n";
        return 1;
    }
    ++invalid_contracts;
    if (scaled_block_mean_u16_48x60(nullptr, 1, 1, nullptr)) {
        std::cerr << "null input and output were accepted\n";
        return 1;
    }
    ++invalid_contracts;
    if (invalid_contracts != kInvalidContracts) {
        std::cerr << "invalid contract count mismatch\n";
        return 1;
    }

    std::cout << "PASS native_aura_grid_average rows=" << names.size()
              << " distinct_widths=" << widths.size()
              << " distinct_heights=" << heights.size()
              << " exact_output_words=" << checked_output_words
              << " input_words_preserved=" << input_words_preserved
              << " guard_words=" << guard_words_preserved
              << " zero_area_cells=" << zero_area_cells
              << " numerator_wrap_cells=" << numerator_wrap_cells
              << " nonzero_output_words=" << nonzero_output_words
              << " invalid_contracts=" << invalid_contracts << "/"
              << kInvalidContracts << " all_exact=true\n";
    return 0;
}
