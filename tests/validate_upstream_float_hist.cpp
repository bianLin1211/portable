#include "vibra/histogram.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace {

bool parse_u32(std::string_view text, std::uint32_t& value) {
    if (text.empty()) return false;
    const char* first = text.data();
    const char* last = first + text.size();
    const auto result = std::from_chars(first, last, value, 10);
    return result.ec == std::errc{} && result.ptr == last;
}

bool hex_nibble(char c, std::uint32_t& value) {
    if (c >= '0' && c <= '9') {
        value = static_cast<std::uint32_t>(c - '0');
        return true;
    }
    if (c >= 'a' && c <= 'f') {
        value = static_cast<std::uint32_t>(c - 'a' + 10);
        return true;
    }
    return false;
}

// Hex strings in the capture represent in-memory little-endian bytes.
bool little_endian_words(std::string_view text,
                         std::size_t expected_words,
                         std::vector<std::uint32_t>& words) {
    if (text.size() != expected_words * 8) return false;
    words.resize(expected_words);
    for (std::size_t i = 0; i < expected_words; ++i) {
        std::uint32_t result = 0;
        for (unsigned byte = 0; byte < 4; ++byte) {
            std::uint32_t high = 0, low = 0;
            if (!hex_nibble(text[i * 8 + byte * 2], high) ||
                !hex_nibble(text[i * 8 + byte * 2 + 1], low)) {
                return false;
            }
            result |= (high << 4 | low) << (byte * 8);
        }
        words[i] = result;
    }
    return true;
}

bool to_float_words(std::string_view text,
                    std::size_t expected_words,
                    std::vector<float>& values) {
    std::vector<std::uint32_t> bits;
    if (!little_endian_words(text, expected_words, bits)) return false;
    values.resize(expected_words);
    if (expected_words != 0) {
        std::memcpy(values.data(), bits.data(), expected_words * 4);
    }
    return true;
}

std::vector<std::string_view> split_tabs(const std::string& line) {
    std::vector<std::string_view> fields;
    std::string_view view(line);
    std::size_t begin = 0;
    for (;;) {
        const std::size_t tab = view.find('\t', begin);
        if (tab == std::string_view::npos) {
            fields.push_back(view.substr(begin));
            return fields;
        }
        fields.push_back(view.substr(begin, tab - begin));
        begin = tab + 1;
    }
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::ifstream input(argv[1], std::ios::binary);
    std::string line;
    bool header = input && static_cast<bool>(std::getline(input, line));
    if (!header) {
        input.close();
        input.clear();
        input.open(std::string(argv[1]) + "/native_upstream_float_hist_vectors.tsv",
                   std::ios::binary);
        header = input && static_cast<bool>(std::getline(input, line));
    }
    if (!input) return 2;
    if (!header) return 1;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line != "name\trows\tcols\tbins\tinput_hex\tinitial_hex\toutput_hex") {
        std::fprintf(stderr, "FAIL upstream_float_hist unexpected header\n");
        return 1;
    }

    constexpr std::size_t kGuardWords = 8;
    constexpr std::uint32_t kGuard = 0xa5a5a55au;
    std::uint64_t rows_checked = 0;
    std::uint64_t histogram_words = 0;
    std::uint64_t input_words = 0;
    std::uint64_t guard_words = 0;
    std::uint64_t changed_bins = 0;
    std::uint64_t populated_bins = 0;
    std::uint64_t total_increments = 0;
    std::uint64_t full_frame_increments = 0;
    bool have_full_frame = false;
    bool ok = true;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        const auto fields = split_tabs(line);
        if (fields.size() != 7) {
            std::fprintf(stderr, "FAIL upstream_float_hist columns row %llu\n",
                         static_cast<unsigned long long>(rows_checked + 1));
            ok = false;
            break;
        }
        std::uint32_t rows = 0, cols = 0, bins = 0;
        if (!parse_u32(fields[1], rows) || !parse_u32(fields[2], cols) ||
            !parse_u32(fields[3], bins) || fields[0].empty() ||
            bins < 1 || bins > 32767 || rows > 1000000u || cols > 1000000u) {
            std::fprintf(stderr, "FAIL upstream_float_hist metadata row %llu\n",
                         static_cast<unsigned long long>(rows_checked + 1));
            ok = false;
            break;
        }
        const std::uint64_t count64 = static_cast<std::uint64_t>(rows) * cols;
        if (count64 > 0x7fffffffu || (count64 & 7u) != 0) {
            std::fprintf(stderr, "FAIL upstream_float_hist count row %llu\n",
                         static_cast<unsigned long long>(rows_checked + 1));
            ok = false;
            break;
        }
        const std::size_t count = static_cast<std::size_t>(count64);
        std::vector<float> values;
        if (count == 0) {
            if (fields[4] != "-") {
                std::fprintf(stderr, "FAIL upstream_float_hist empty row %llu\n",
                             static_cast<unsigned long long>(rows_checked + 1));
                ok = false;
                break;
            }
        } else if (!to_float_words(fields[4], count, values)) {
            std::fprintf(stderr, "FAIL upstream_float_hist input hex row %llu\n",
                         static_cast<unsigned long long>(rows_checked + 1));
            ok = false;
            break;
        }
        std::vector<std::uint32_t> initial, expected;
        if (!little_endian_words(fields[5], bins, initial) ||
            !little_endian_words(fields[6], bins, expected)) {
            std::fprintf(stderr, "FAIL upstream_float_hist histogram hex row %llu\n",
                         static_cast<unsigned long long>(rows_checked + 1));
            ok = false;
            break;
        }
        std::vector<float> source_before = values;
        std::vector<std::uint32_t> storage(bins + 2 * kGuardWords, kGuard);
        std::copy(initial.begin(), initial.end(), storage.begin() + kGuardWords);
        const bool accepted = vibra::portable::histogram_rounded_f32(
            values.empty() ? nullptr : values.data(), count,
            storage.data() + kGuardWords, static_cast<std::int32_t>(bins));
        if (!accepted) {
            std::fprintf(stderr, "FAIL upstream_float_hist rejected native row %llu\n",
                         static_cast<unsigned long long>(rows_checked + 1));
            ok = false;
            break;
        }
        for (std::size_t i = 0; i < kGuardWords; ++i) {
            if (storage[i] != kGuard || storage[kGuardWords + bins + i] != kGuard) {
                std::fprintf(stderr, "FAIL upstream_float_hist guard row %llu\n",
                             static_cast<unsigned long long>(rows_checked + 1));
                ok = false;
            }
        }
        guard_words += 2 * kGuardWords;
        if (!values.empty() &&
            std::memcmp(source_before.data(), values.data(), count * 4) != 0) {
            std::fprintf(stderr, "FAIL upstream_float_hist source changed row %llu\n",
                         static_cast<unsigned long long>(rows_checked + 1));
            ok = false;
        }
        if (!ok) break;
        std::uint64_t row_increments = 0;
        for (std::uint32_t i = 0; i < bins; ++i) {
            const std::uint32_t actual = storage[kGuardWords + i];
            if (actual != expected[i]) {
                std::fprintf(stderr,
                             "FAIL upstream_float_hist row %llu bin %u actual %u expected %u\n",
                             static_cast<unsigned long long>(rows_checked + 1),
                             i, actual, expected[i]);
                ok = false;
                break;
            }
            row_increments += actual;
            if (actual != 0) ++populated_bins;
            if (actual != initial[i]) ++changed_bins;
        }
        if (!ok) break;
        if (row_increments > count) {
            std::fprintf(stderr, "FAIL upstream_float_hist count bound row %llu\n",
                         static_cast<unsigned long long>(rows_checked + 1));
            ok = false;
            break;
        }
        if (rows == 480 && cols == 640 && bins == 256) {
            have_full_frame = true;
            full_frame_increments = row_increments;
        }
        histogram_words += bins;
        input_words += count;
        total_increments += row_increments;
        ++rows_checked;
    }

    // Additional portable contract checks. Failed calls must not touch storage.
    if (ok) {
        std::array<float, 8> source = {
            0.0f, 0.5f, 1.5f, 2.5f, -0.5f, -0.50000006f, 255.0f, 3.5f};
        std::array<std::uint32_t, 16> rejected_storage;
        rejected_storage.fill(0x24681357u);
        const auto rejects = [&](const float* values, std::size_t count,
                                 std::uint32_t* hist, std::int32_t bins) {
            const auto before = rejected_storage;
            if (vibra::portable::histogram_rounded_f32(values, count, hist, bins)) {
                return false;
            }
            return rejected_storage == before;
        };
        std::uint64_t invalid_checked = 0;
        const auto check_reject = [&](const float* values, std::size_t count,
                                      std::uint32_t* hist, std::int32_t bins) {
            ++invalid_checked;
            if (!rejects(values, count, hist, bins)) ok = false;
        };
        check_reject(nullptr, 8, rejected_storage.data(), 4);
        check_reject(source.data(), 8, nullptr, 4);
        for (std::size_t count : {std::size_t{1}, std::size_t{7},
                                  std::size_t{9}, std::size_t{15}}) {
            check_reject(source.data(), count, rejected_storage.data(), 4);
        }
        check_reject(source.data(), std::size_t{0x80000008u},
                     rejected_storage.data(), 4);
        for (std::int32_t bins : {0, -1, 32768, 2147483647, -2147483647 - 1}) {
            check_reject(source.data(), 8, rejected_storage.data(), bins);
        }
        std::array<std::uint32_t, 64> cleared;
        cleared.fill(0xdeadbeefu);
        const bool zero_ok = vibra::portable::histogram_rounded_f32(
            nullptr, 0, cleared.data(), static_cast<std::int32_t>(cleared.size()));
        for (std::uint32_t value : cleared) {
            if (value != 0) ok = false;
        }
        if (!ok || invalid_checked != 12 || !zero_ok) {
            std::fprintf(stderr, "FAIL upstream_float_hist invalid contracts\n");
            ok = false;
        }
        if (rows_checked != 25 || histogram_words != 72509 ||
            input_words != 308240 || guard_words != 400 ||
            changed_bins != 72509 || !have_full_frame) {
            std::fprintf(stderr, "FAIL upstream_float_hist frozen totals\n");
            ok = false;
        }
        if (ok) {
            std::printf(
                "PASS upstream_float_hist rows=%llu histogram_words=%llu "
                "exact_histogram_words=%llu input_words_preserved=%llu "
                "guard_words_preserved=%llu changed_bins=%llu populated_bins=%llu "
                "total_increments=%llu full_frame_increments=%llu "
                "invalid_contracts=%llu/%llu all_exact=true\n",
                static_cast<unsigned long long>(rows_checked),
                static_cast<unsigned long long>(histogram_words),
                static_cast<unsigned long long>(histogram_words),
                static_cast<unsigned long long>(input_words),
                static_cast<unsigned long long>(guard_words),
                static_cast<unsigned long long>(changed_bins),
                static_cast<unsigned long long>(populated_bins),
                static_cast<unsigned long long>(total_increments),
                static_cast<unsigned long long>(full_frame_increments),
                static_cast<unsigned long long>(invalid_checked),
                static_cast<unsigned long long>(invalid_checked));
        }
    }
    return ok ? 0 : 1;
}
