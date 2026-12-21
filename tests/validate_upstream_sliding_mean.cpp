#include "vibra/sliding_mean.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr std::uint32_t kGuard = 0xa5a5a55au;
constexpr std::size_t kGuardWords = 8;
constexpr char kHeader[] =
    "case\tcount\tpointer\tinput_hex\toutput_hex\tprefix_guard_hex\tsuffix_guard_hex";

struct Diagnostics {
    std::uint64_t wrapped_additions = 0;
    std::uint64_t negative_sum_windows = 0;
    std::uint64_t no_nonnegative_windows = 0;
    std::uint64_t negative_mean_words = 0;
    std::uint64_t changed_words = 0;
};

bool load_bits(std::int32_t value, std::uint32_t& bits) noexcept {
    std::memcpy(&bits, &value, sizeof(bits));
    return true;
}

void store_bits(std::int32_t& value, std::uint32_t bits) noexcept {
    std::memcpy(&value, &bits, sizeof(bits));
}

std::int32_t hex_digit(const char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool decode_words(const std::string& text, std::vector<std::uint32_t>& output) {
    output.clear();
    if (text == "-") return true;
    if (text.empty() || text.size() % 8 != 0) return false;
    output.reserve(text.size() / 8);
    for (std::size_t offset = 0; offset < text.size(); offset += 8) {
        std::uint32_t word = 0;
        for (std::size_t byte = 0; byte < 4; ++byte) {
            const int high = hex_digit(text[offset + 2 * byte]);
            const int low = hex_digit(text[offset + 2 * byte + 1]);
            if (high < 0 || low < 0) return false;
            word |= static_cast<std::uint32_t>(high * 16 + low) << (8 * byte);
        }
        output.push_back(word);
    }
    return true;
}

bool parse_count(std::string_view text, std::int32_t& count) {
    std::int64_t parsed = -1;
    const char* begin = text.data();
    const char* end = begin + text.size();
    const auto result = std::from_chars(begin, end, parsed, 10);
    if (text.empty() || text[0] == '-' || result.ec != std::errc{} || result.ptr != end ||
        parsed < 0 || parsed > std::numeric_limits<std::int32_t>::max()) {
        return false;
    }
    count = static_cast<std::int32_t>(parsed);
    return true;
}

std::vector<std::string_view> split(std::string_view line, char delimiter) {
    std::vector<std::string_view> pieces;
    std::size_t start = 0;
    for (;;) {
        const std::size_t position = line.find(delimiter, start);
        if (position == std::string_view::npos) {
            pieces.push_back(line.substr(start));
            return pieces;
        }
        pieces.push_back(line.substr(start, position - start));
        start = position + 1;
    }
}

bool has_guards(const std::vector<std::uint32_t>& words) {
    if (words.size() != kGuardWords) return false;
    for (const std::uint32_t word : words) {
        if (word != kGuard) return false;
    }
    return true;
}

std::vector<std::uint32_t> replay(const std::vector<std::uint32_t>& inputs,
                                  Diagnostics& diagnostics) {
    std::vector<std::uint32_t> result;
    result.reserve(inputs.size());
    for (std::size_t center = 0; center < inputs.size(); ++center) {
        const std::size_t low = center > 3 ? center - 3 : 0;
        const std::size_t high = inputs.size() - 1 < center + 3 ? inputs.size() - 1
                                                                  : center + 3;
        std::uint32_t sum = 0;
        std::uint32_t valid = 0;
        for (std::size_t index = low; index <= high; ++index) {
            const std::uint32_t value = inputs[index];
            if ((value & 0x80000000u) != 0) continue;
            if (static_cast<std::uint64_t>(sum) + value > 0xffffffffULL) {
                ++diagnostics.wrapped_additions;
            }
            sum += value;
            ++valid;
        }
        std::uint32_t mean_word = 0xffffffffu;
        if (valid == 0) {
            ++diagnostics.no_nonnegative_windows;
        } else {
            std::int64_t signed_sum = static_cast<std::int64_t>(sum);
            if ((sum & 0x80000000u) != 0) signed_sum -= (static_cast<std::int64_t>(1) << 32);
            if (signed_sum < 0) ++diagnostics.negative_sum_windows;
            const std::int64_t magnitude = signed_sum < 0 ? -signed_sum : signed_sum;
            const std::int64_t quotient = magnitude / static_cast<std::int64_t>(valid);
            mean_word = static_cast<std::uint32_t>(static_cast<std::int32_t>(
                signed_sum < 0 ? -quotient : quotient));
        }
        if ((mean_word & 0x80000000u) != 0) ++diagnostics.negative_mean_words;
        result.push_back(mean_word);
    }
    return result;
}

bool read_file(const std::filesystem::path& path, std::string& contents) {
    std::ifstream input(path, std::ios::binary);
    if (!input) return false;
    input.seekg(0, std::ios::end);
    const std::streamoff length = input.tellg();
    if (length < 0) return false;
    contents.resize(static_cast<std::size_t>(length));
    input.seekg(0, std::ios::beg);
    return length == 0 || static_cast<bool>(input.read(contents.data(), length));
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: validate_upstream_sliding_mean [testdata_dir_or_tsv]\n";
        return 64;
    }
    std::filesystem::path path(argv[1]);
    if (std::filesystem::is_directory(path)) {
        path /= "native_upstream_sliding_mean_vectors.tsv";
    }
    std::string text;
    if (!read_file(path, text)) {
        std::cerr << "cannot read " << path.string() << "\n";
        return 66;
    }
    if (text.empty() || text.back() != '\n') {
        std::cerr << "FAIL capture must end in LF\n";
        return 1;
    }
    if (text.find('\r') != std::string::npos) {
        std::cerr << "FAIL frozen capture contains CR\n";
        return 1;
    }
    const std::vector<std::string_view> lines = split(
        std::string_view(text).substr(0, text.size() - 1), '\n');
    if (lines.empty() || lines[0] != kHeader) {
        std::cerr << "FAIL capture header\n";
        return 1;
    }

    std::vector<std::string> names;
    Diagnostics diag;
    std::uint64_t words_checked = 0;
    std::uint64_t nullable_calls = 0;
    std::uint64_t empty_guarded_calls = 0;
    std::uint64_t positive_calls = 0;
    std::uint64_t portable_calls = 0;
    std::uint64_t guard_words_preserved = 0;
    std::uint64_t full_frame_words = 0;
    std::uint64_t rows = 0;
    bool all_exact = true;

    for (std::size_t line_number = 1; line_number < lines.size(); ++line_number) {
        const std::vector<std::string_view> columns = split(lines[line_number], '\t');
        if (columns.size() != 7) {
            std::cerr << "FAIL row " << line_number << " expected seven columns\n";
            return 1;
        }
        const std::string name(columns[0]);
        if (name.empty() || std::find(names.begin(), names.end(), name) != names.end()) {
            std::cerr << "FAIL missing or duplicate case name\n";
            return 1;
        }
        names.push_back(name);
        std::int32_t count = 0;
        std::vector<std::uint32_t> input, observed, prefix, suffix;
        if (!parse_count(columns[1], count) || !decode_words(std::string(columns[3]), input) ||
            !decode_words(std::string(columns[4]), observed) ||
            !decode_words(std::string(columns[5]), prefix) ||
            !decode_words(std::string(columns[6]), suffix) ||
            input.size() != static_cast<std::size_t>(count) ||
            observed.size() != input.size() || !has_guards(prefix) || !has_guards(suffix)) {
            std::cerr << "FAIL malformed frozen row " << name << "\n";
            return 1;
        }
        const std::string_view pointer = columns[2];
        if (pointer == "null") {
            if (count != 0 || !input.empty()) {
                std::cerr << "FAIL unexpectedly supported null capture " << name << "\n";
                return 1;
            }
            ++nullable_calls;
        } else if (pointer == "guarded") {
            if (count == 0) ++empty_guarded_calls;
        } else {
            std::cerr << "FAIL unknown pointer mode\n";
            return 1;
        }
        if (count > 0) ++positive_calls;
        rows++;
        words_checked += input.size();

        // Fresh-window replay of the observed output, independent of the
        // sliding-window state retained by the portable implementation.
        const std::vector<std::uint32_t> expected = replay(input, diag);
        if (observed != expected) {
            std::cerr << "FAIL native replay mismatch " << name << "\n";
            all_exact = false;
        }
        for (std::size_t i = 0; i < input.size(); ++i) {
            diag.changed_words += input[i] != observed[i];
        }

        // Feed the portable routine only captured original bits and sentinel
        // guards. Its result must equal the frozen native output, including the
        // wrapped sums, negative quotients, and no-valid sentinel words.
        const std::size_t total = kGuardWords * 2 + input.size();
        std::vector<std::int32_t> storage(total);
        for (std::size_t i = 0; i < total; ++i) {
            store_bits(storage[i], kGuard);
        }
        for (std::size_t i = 0; i < input.size(); ++i) {
            store_bits(storage[kGuardWords + i], input[i]);
        }
        const std::vector<std::uint32_t> saved_guards = [&] {
            std::vector<std::uint32_t> bits;
            for (std::size_t i = 0; i < total; ++i) {
                std::uint32_t word = 0;
                load_bits(storage[i], word);
                bits.push_back(word);
            }
            return bits;
        }();
        std::int32_t* const pointer_to_call =
            pointer == "null" ? nullptr : storage.data() + kGuardWords;
        const bool called = vibra::portable::centered_nonnegative_mean_i32(pointer_to_call, count);
        ++portable_calls;
        if (!called) {
            std::cerr << "FAIL portable rejected captured call " << name << "\n";
            all_exact = false;
        } else {
            for (std::size_t i = 0; i < total; ++i) {
                std::uint32_t bits = 0;
                load_bits(storage[i], bits);
                std::uint32_t wanted = kGuard;
                if (pointer != "null" && i >= kGuardWords && i < kGuardWords + input.size()) {
                    wanted = observed[i - kGuardWords];
                }
                const bool is_payload =
                    pointer != "null" && i >= kGuardWords && i < kGuardWords + input.size();
                if (bits != wanted || (!is_payload && bits != saved_guards[i])) {
                    std::cerr << "FAIL portable value or guard mismatch " << name << " word=" << i
                              << "\n";
                    all_exact = false;
                    break;
                }
            }
            guard_words_preserved += kGuardWords * 2;
        }
        if (name == "full_frame_nonnegative_heavy_307200") {
            if (count != 640 * 480) {
                std::cerr << "FAIL full frame count\n";
                return 1;
            }
            full_frame_words = input.size();
        }
    }

    std::uint64_t invalid_contracts = 0;
    std::uint64_t invalid_passed = 0;
    auto rejects = [&](std::int32_t* pointer, std::int32_t count, bool before_nonnull) {
        ++invalid_contracts;
        std::vector<std::uint32_t> before;
        if (before_nonnull) {
            for (std::size_t i = 0; i < 6; ++i) {
                std::uint32_t bits = 0;
                load_bits(pointer[i], bits);
                before.push_back(bits);
            }
        }
        const bool accepted = vibra::portable::centered_nonnegative_mean_i32(pointer, count);
        bool unchanged = true;
        if (before_nonnull) {
            for (std::size_t i = 0; i < before.size(); ++i) {
                std::uint32_t bits = 0;
                load_bits(pointer[i], bits);
                unchanged = unchanged && bits == before[i];
            }
        }
        invalid_passed += !accepted && unchanged;
    };
    std::int32_t rejected_storage[6] = {0, 1, 7, -1, 5, -2147483647};
    rejects(nullptr, 1, false);
    rejects(nullptr, std::numeric_limits<std::int32_t>::max(), false);
    rejects(nullptr, -1, false);
    rejects(nullptr, std::numeric_limits<std::int32_t>::min(), false);
    rejects(rejected_storage, -1, true);
    rejects(rejected_storage, std::numeric_limits<std::int32_t>::min(), true);

    const bool verified =
        rows == 29 && nullable_calls == 1 && empty_guarded_calls == 1 && positive_calls == 27 &&
        portable_calls == 29 && words_checked == 308363 && guard_words_preserved == 464 &&
        diag.changed_words == 308330 && diag.wrapped_additions == 623088 &&
        diag.negative_sum_windows == 219937 && diag.no_nonnegative_windows == 7 &&
        diag.negative_mean_words == 219942 && full_frame_words == 307200 &&
        invalid_passed == invalid_contracts && all_exact;
    if (!verified) {
        std::cerr << "FAIL sliding-mean validation totals or exactness\n";
        return 1;
    }
    std::cout << "PASS upstream_sliding_mean rows=" << rows
              << " nullable_calls=" << nullable_calls
              << " empty_guarded_calls=" << empty_guarded_calls
              << " positive_calls=" << positive_calls << " portable_calls=" << portable_calls
              << " words_checked=" << words_checked
              << " changed_words=" << diag.changed_words
              << " guard_words_preserved=" << guard_words_preserved
              << " wrapped_additions=" << diag.wrapped_additions
              << " negative_sum_windows=" << diag.negative_sum_windows
              << " no_nonnegative_windows=" << diag.no_nonnegative_windows
              << " negative_mean_words=" << diag.negative_mean_words
              << " full_frame_words=" << full_frame_words << " invalid_contracts="
              << invalid_passed << "/" << invalid_contracts << " all_exact=true\n";
    return 0;
}
