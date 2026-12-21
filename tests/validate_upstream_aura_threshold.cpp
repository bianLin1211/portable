#include "vibra/threshold_matrix.hpp"

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <limits>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {

using vibra::portable::threshold_uint32_rows_48x60;

bool decode_hex(const std::string& text, std::vector<std::uint8_t>& bytes) {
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

std::uint32_t load_le32(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) |
           (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) |
           (static_cast<std::uint32_t>(p[3]) << 24);
}

bool words_from_hex(const std::string& text, std::vector<std::uint32_t>& words) {
    std::vector<std::uint8_t> bytes;
    if (!decode_hex(text, bytes) || bytes.size() % 4 != 0) return false;
    words.resize(bytes.size() / 4);
    for (std::size_t i = 0; i < words.size(); ++i) {
        words[i] = load_le32(bytes.data() + i * 4);
    }
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: validate_upstream_aura_threshold TESTDATA_DIR\n";
        return 64;
    }
    const std::string base = argv[1];
    std::ifstream input(base + "/native_aura_threshold_vectors.tsv",
                        std::ios::binary);
    if (!input) {
        std::cerr << "cannot open native_aura_threshold_vectors.tsv\n";
        return 2;
    }

    constexpr std::size_t kRows = 48;
    constexpr std::size_t kColumns = 60;
    constexpr std::size_t kMaxStride =
        static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) /
        kRows;
    const std::string header = "case\tstride_words\tinput_hex\toutput_hex";
    std::string line;
    if (!std::getline(input, line)) return 1;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line != header) {
        std::cerr << "unexpected frozen vector header\n";
        return 1;
    }

    std::size_t rows_checked = 0;
    std::size_t total_words = 0;
    std::size_t padding_words = 0;
    std::size_t masked_active_words = 0;
    std::size_t native_changed_words = 0;
    std::set<std::size_t> strides;
    std::set<std::uint32_t> thresholds;
    while (std::getline(input, line)) {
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
        if (fields.size() != 4 || fields[0].empty()) {
            std::cerr << "malformed vector row\n";
            return 1;
        }
        const std::string& name = fields[0];
        std::size_t parsed = 0;
        unsigned long long stride_value = 0;
        try {
            stride_value = std::stoull(fields[1], &parsed, 10);
        } catch (const std::exception&) {
            std::cerr << name << ": invalid stride\n";
            return 1;
        }
        if (parsed != fields[1].size() || stride_value < kColumns ||
            stride_value > kMaxStride ||
            stride_value > std::numeric_limits<std::size_t>::max() / kRows) {
            std::cerr << name << ": unsupported captured stride\n";
            return 1;
        }
        const std::size_t stride = static_cast<std::size_t>(stride_value);
        const std::size_t words = stride * kRows;
        std::vector<std::uint32_t> native_input;
        std::vector<std::uint32_t> native_output;
        if (!words_from_hex(fields[2], native_input) ||
            !words_from_hex(fields[3], native_output) ||
            native_input.size() != words || native_output.size() != words) {
            std::cerr << name << ": invalid frozen hex or word count\n";
            return 1;
        }

        // Independently compute the expected cutoff from the sum after the
        // reserved columns are cleared.  Unsigned arithmetic is modulo 2^32.
        std::uint32_t sum = 0;
        for (std::size_t row = 0; row < kRows; ++row) {
            for (std::size_t column = 6; column < 54; ++column) {
                sum += native_input[row * stride + column];
            }
        }
        const std::uint32_t tripled = sum * 3u;
        const std::uint32_t expected_threshold = tripled / 11520u;

        std::vector<std::uint32_t> actual = native_input;
        std::uint32_t threshold = 0xDEADCAFEu;
        if (!threshold_uint32_rows_48x60(actual.data(), stride, threshold)) {
            std::cerr << name << ": valid call rejected\n";
            return 1;
        }
        if (threshold != expected_threshold) {
            std::cerr << name << ": cutoff expected=" << expected_threshold
                      << " actual=" << threshold << "\n";
            return 1;
        }
        for (std::size_t i = 0; i < words; ++i) {
            if (actual[i] != native_output[i]) {
                std::cerr << name << ": native output mismatch at word " << i
                          << " expected=" << native_output[i]
                          << " actual=" << actual[i] << "\n";
                return 1;
            }
            if (native_input[i] != native_output[i]) ++native_changed_words;
            const std::size_t column = i % stride;
            const std::uint32_t before = native_input[i];
            const std::uint32_t after = native_output[i];
            if (column >= kColumns) {
                ++padding_words;
                if (before != after) {
                    std::cerr << name << ": native padding changed\n";
                    return 1;
                }
            } else if (column >= 6 && column < 54 && before != 0 &&
                       after == 0) {
                ++masked_active_words;
                if (before >= expected_threshold) {
                    std::cerr << name << ": active value above cutoff was masked\n";
                    return 1;
                }
            }
        }
        ++rows_checked;
        total_words += words;
        strides.insert(stride);
        thresholds.insert(threshold);
    }
    if (rows_checked != 14) {
        std::cerr << "expected 14 captured matrices\n";
        return 1;
    }

    const std::size_t invalid_contracts = 5;
    std::uint32_t guard = 0x13572468u;
    std::uint32_t invalid_threshold = 0xdeadbeefu;
    if (threshold_uint32_rows_48x60(nullptr, 64, invalid_threshold) ||
        invalid_threshold != 0) {
        std::cerr << "null matrix contract failed\n";
        return 1;
    }
    const std::size_t rejected_strides[] = {0, 59, kMaxStride + 1,
                                            std::numeric_limits<std::size_t>::max()};
    for (std::size_t rejected : rejected_strides) {
        invalid_threshold = 0xdeadbeefu;
        if (threshold_uint32_rows_48x60(&guard, rejected, invalid_threshold) ||
            invalid_threshold != 0 || guard != 0x13572468u) {
            std::cerr << "invalid stride contract failed: " << rejected << "\n";
            return 1;
        }
    }

    // Changing only the pre-cleared garbage columns cannot change either the
    // cutoff or the result.  This is an additional algebraic check beyond the
    // fourteen directly captured native calls.
    std::vector<std::uint32_t> changed_reserved(kRows * 61);
    for (std::size_t row = 0; row < kRows; ++row) {
        for (std::size_t column = 0; column < 61; ++column) {
            if (column >= 6 && column < 54) {
                changed_reserved[row * 61 + column] =
                    static_cast<std::uint32_t>(777u + row * 3u + column);
            } else if (column < 60) {
                changed_reserved[row * 61 + column] =
                    static_cast<std::uint32_t>(0xA5000000u + row + column);
            } else {
                changed_reserved[row * 61 + column] =
                    static_cast<std::uint32_t>(0xC0DE5000u) ^
                    static_cast<std::uint32_t>(row);
            }
        }
    }
    const std::vector<std::uint32_t> input_copy = changed_reserved;
    std::uint32_t algebraic_threshold = 0;
    if (!threshold_uint32_rows_48x60(changed_reserved.data(), 61,
                                     algebraic_threshold)) {
        std::cerr << "additional algebraic call failed\n";
        return 1;
    }
    std::uint32_t expected_sum = 0;
    for (std::size_t row = 0; row < kRows; ++row) {
        for (std::size_t column = 6; column < 54; ++column) {
            expected_sum += input_copy[row * 61 + column];
        }
    }
    if (algebraic_threshold != (expected_sum * 3u) / 11520u) {
        std::cerr << "additional cutoff mismatch\n";
        return 1;
    }
    for (std::size_t row = 0; row < kRows; ++row) {
        for (std::size_t column = 0; column < 61; ++column) {
            const std::size_t i = row * 61 + column;
            std::uint32_t expected = input_copy[i];
            if (column < 6 || (column >= 54 && column < 60)) expected = 0;
            else if (column < 60 && expected < algebraic_threshold) expected = 0;
            if (changed_reserved[i] != expected) {
                std::cerr << "additional algebraic output mismatch\n";
                return 1;
            }
        }
    }

    std::cout << "PASS native_aura_threshold rows=" << rows_checked
              << " stride_variants=" << strides.size()
              << " checked_words=" << total_words
              << " native_changed_words=" << native_changed_words
              << " masked_nonzero_active_words=" << masked_active_words
              << " thresholds_exercised=" << thresholds.size()
              << " padding_words_preserved=" << padding_words
              << " invalid_contracts=" << invalid_contracts << "/"
              << invalid_contracts
              << " reserved_junk_invariance=true all_exact=true\n";
    return 0;
}
