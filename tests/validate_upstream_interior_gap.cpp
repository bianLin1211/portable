#include "vibra/interior_gap.hpp"

#include <array>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

constexpr std::uint32_t kGuard = 0xa5a5a55au;
constexpr std::size_t kGuards = 16u;
constexpr const char *kHeader =
    "case\ta_offset_words\tb_offset_words\tcount\tunused_r9\tinput_hex\toutput_hex";

std::int32_t from_bits(std::uint32_t bits) {
    std::int32_t value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

std::uint32_t to_bits(std::int32_t value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

std::vector<std::uint32_t> parse_hex(const std::string &text) {
    if (text.empty() || text.size() % 8u != 0u) throw std::runtime_error("invalid workspace hex length");
    std::vector<std::uint32_t> words(text.size() / 8u, 0u);
    auto nibble = [](char ch) -> unsigned {
        if (ch >= '0' && ch <= '9') return static_cast<unsigned>(ch - '0');
        if (ch >= 'a' && ch <= 'f') return static_cast<unsigned>(ch - 'a' + 10);
        throw std::runtime_error("workspace hex is not lowercase hexadecimal");
    };
    for (std::size_t i = 0; i < words.size(); ++i) {
        for (unsigned byte = 0; byte < 4u; ++byte) {
            const unsigned hi = nibble(text[i * 8u + byte * 2u]);
            const unsigned lo = nibble(text[i * 8u + byte * 2u + 1u]);
            words[i] |= (hi << 4 | lo) << (byte * 8u);
        }
    }
    return words;
}

std::int32_t parse_decimal(const std::string &text, std::int64_t low,
                           std::int64_t high) {
    std::int64_t value = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size() ||
        text.empty() || value < low || value > high) {
        throw std::runtime_error("invalid signed decimal field: " + text);
    }
    return static_cast<std::int32_t>(value);
}

struct Stats {
    std::size_t positive_cases = 0;
    std::size_t nonpositive_cases = 0;
    std::size_t null_cases = 0;
    std::size_t nonnull_cases = 0;
    std::size_t alias_cases = 0;
    std::size_t workspace_words = 0;
    std::size_t max_workspace = 0;
    std::size_t changed_words = 0;
    std::size_t guard_words = 0;
    std::size_t prefix_changed = 0;
    std::size_t interpolated_cases = 0;
    std::size_t interpolation_writes = 0;
    std::size_t interpolation_changed = 0;
    std::size_t product_wraps = 0;
    std::size_t sum_wraps = 0;
    std::size_t negative_quotients = 0;
    std::size_t max_count = 0;
    std::set<std::int32_t> r9_values;
};

std::uint32_t distance(std::int32_t x, std::int32_t y) {
    std::int64_t delta = static_cast<std::int64_t>(x) - static_cast<std::int64_t>(y);
    if (delta < 0) delta = -delta;
    return static_cast<std::uint32_t>(delta);
}

void replay(const std::vector<std::uint32_t> &original, std::int32_t a_off,
            std::int32_t b_off, std::int32_t count,
            std::vector<std::uint32_t> &expected, Stats &s) {
    expected = original;
    if (a_off == -1 || b_off == -1) {
        if (a_off != -1 || b_off != -1 || count > 0) throw std::runtime_error("invalid null fixture");
        return;
    }
    if (a_off < static_cast<std::int32_t>(kGuards) ||
        b_off < static_cast<std::int32_t>(kGuards) ||
        static_cast<std::size_t>(a_off) >= original.size() - kGuards ||
        static_cast<std::size_t>(b_off) >= original.size() - kGuards) {
        throw std::runtime_error("pointer offset outside workspace interior");
    }
    if (count <= 0) return;
    const std::size_t a = static_cast<std::size_t>(a_off);
    const std::size_t b = static_cast<std::size_t>(b_off);
    const std::size_t n = static_cast<std::size_t>(count);
    if (a + n > original.size() - kGuards || b + n > original.size() - kGuards) {
        throw std::runtime_error("array extends outside guarded workspace");
    }
    if (a != b && !(a + n <= b || b + n <= a)) throw std::runtime_error("partial overlap in capture");
    auto anchor = [&](std::size_t offset) -> std::pair<std::int32_t, std::uint32_t> {
        for (std::int32_t index = count - 1; index >= 0; --index) {
            const std::uint32_t word = expected[offset + static_cast<std::size_t>(index)];
            if ((word & 0x80000000u) == 0u) return {index, word};
        }
        return {0, 0xffffffffu};
    };
    const auto [a_anchor, va] = anchor(a);
    const auto [b_anchor, vb] = anchor(b);
    for (const auto &side : {std::pair<std::size_t, std::int32_t>{a, a_anchor},
                             std::pair<std::size_t, std::int32_t>{b, b_anchor}}) {
        for (std::int32_t i = side.second - 1; i >= 0; --i) {
            const std::size_t at = side.first + static_cast<std::size_t>(i);
            if ((expected[at] & 0x80000000u) != 0u) {
                if (expected[at] != expected[at + 1u]) ++s.prefix_changed;
                expected[at] = expected[at + 1u];
            }
        }
    }
    if (a_anchor == b_anchor || va == 0xffffffffu || vb == 0xffffffffu) return;
    ++s.interpolated_cases;
    const std::int32_t low = a_anchor < b_anchor ? a_anchor : b_anchor;
    const std::int32_t high = a_anchor < b_anchor ? b_anchor : a_anchor;
    const std::int32_t span = high - low;
    const std::uint32_t half = static_cast<std::uint32_t>(span / 2);
    for (std::int32_t column = low; column <= high; ++column) {
        const std::uint64_t product_a = static_cast<std::uint64_t>(
            distance(column, b_anchor)) * va;
        const std::uint64_t product_b = static_cast<std::uint64_t>(
            distance(column, a_anchor)) * vb;
        s.product_wraps += (product_a > 0xffffffffULL);
        s.product_wraps += (product_b > 0xffffffffULL);
        const std::uint64_t total = product_a + product_b + half;
        s.sum_wraps += (total > 0xffffffffULL);
        const std::int32_t quotient =
            from_bits(static_cast<std::uint32_t>(total)) / span;
        s.negative_quotients += (quotient < 0);
        const std::uint32_t bits = to_bits(quotient);
        for (const auto &side : {std::pair<std::size_t, std::int32_t>{a, a_anchor},
                                 std::pair<std::size_t, std::int32_t>{b, b_anchor}}) {
            if (column > side.second) {
                const std::size_t at = side.first + static_cast<std::size_t>(column);
                ++s.interpolation_writes;
                if (expected[at] != bits) ++s.interpolation_changed;
                expected[at] = bits;
            }
        }
    }
}

}  // namespace

int main(int argc, char **argv) {
    try {
        if (argc > 2) throw std::runtime_error("usage: validate_upstream_interior_gap [testdata-dir-or-tsv]");
        std::string path = argc == 2 ? argv[1] : "testdata";
        if (path.size() < 4u || path.compare(path.size() - 4u, 4u, ".tsv") != 0) {
            if (!path.empty() && path.back() != '/' && path.back() != '\\') path += '/';
            path += "native_upstream_interior_gap_vectors.tsv";
        }
        std::ifstream input(path, std::ios::binary);
        if (!input) throw std::runtime_error("cannot open frozen native vectors");
        std::string line;
        if (!std::getline(input, line)) throw std::runtime_error("missing header");
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line != kHeader) throw std::runtime_error("unexpected header");
        Stats stats;
        std::set<std::string> names;
        std::size_t portable_calls = 0;
        std::size_t native_compared_words = 0;
        std::size_t supported_nonpositive_calls = 0;
        while (std::getline(input, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) throw std::runtime_error("unexpected blank line");
            std::vector<std::string> fields;
            std::size_t start = 0;
            for (;;) {
                const std::size_t tab = line.find('\t', start);
                fields.push_back(line.substr(start, tab == std::string::npos ? tab : tab - start));
                if (tab == std::string::npos) break;
                start = tab + 1u;
            }
            if (fields.size() != 7u) throw std::runtime_error("expected seven fields");
            const std::string &name = fields[0];
            if (name.empty() || !names.insert(name).second) throw std::runtime_error("invalid or duplicate case name");
            const std::int32_t a_off = parse_decimal(fields[1], -1, std::numeric_limits<std::int32_t>::max());
            const std::int32_t b_off = parse_decimal(fields[2], -1, std::numeric_limits<std::int32_t>::max());
            const std::int32_t count = parse_decimal(fields[3], std::numeric_limits<std::int32_t>::min(),
                                                     std::numeric_limits<std::int32_t>::max());
            const std::int32_t unused = parse_decimal(fields[4], std::numeric_limits<std::int32_t>::min(),
                                                      std::numeric_limits<std::int32_t>::max());
            if (count == std::numeric_limits<std::int32_t>::min()) throw std::runtime_error("unsafe INT_MIN count in capture");
            const std::vector<std::uint32_t> original = parse_hex(fields[5]);
            const std::vector<std::uint32_t> observed = parse_hex(fields[6]);
            if (original.size() != observed.size() || original.size() < 2u * kGuards) {
                throw std::runtime_error("workspace size inconsistency");
            }
            for (std::size_t i = 0; i < kGuards; ++i) {
                if (original[i] != kGuard || original[original.size() - 1u - i] != kGuard ||
                    observed[i] != kGuard || observed[observed.size() - 1u - i] != kGuard) {
                    throw std::runtime_error("native workspace guard failure");
                }
            }
            stats.workspace_words += original.size();
            stats.max_workspace = original.size() > stats.max_workspace ? original.size() : stats.max_workspace;
            stats.guard_words += 2u * kGuards;
            if (a_off == -1) ++stats.null_cases;
            else ++stats.nonnull_cases;
            if (count > 0) {
                ++stats.positive_cases;
                stats.max_count = static_cast<std::size_t>(count) > stats.max_count
                                      ? static_cast<std::size_t>(count) : stats.max_count;
                if (a_off == b_off) ++stats.alias_cases;
            } else {
                ++stats.nonpositive_cases;
            }
            stats.r9_values.insert(unused);
            std::vector<std::uint32_t> expected;
            replay(original, a_off, b_off, count, expected, stats);
            if (expected != observed) throw std::runtime_error("independent replay disagrees with native: " + name);
            for (std::size_t i = 0; i < original.size(); ++i) {
                if (original[i] != observed[i]) ++stats.changed_words;
            }
            std::vector<std::int32_t> storage(original.size());
            for (std::size_t i = 0; i < original.size(); ++i) storage[i] = from_bits(original[i]);
            bool ok = false;
            if (a_off == -1) {
                if (b_off != -1) throw std::runtime_error("half-null capture");
                ok = vibra::portable::fill_interpolated_axis_gap_i32(nullptr, nullptr, count);
                ++supported_nonpositive_calls;
            } else {
                std::int32_t *a = storage.data() + a_off;
                std::int32_t *b = a_off == b_off ? a : storage.data() + b_off;
                ok = vibra::portable::fill_interpolated_axis_gap_i32(a, b, count);
                if (count <= 0) ++supported_nonpositive_calls;
            }
            if (!ok) throw std::runtime_error("portable rejected supported native case: " + name);
            for (std::size_t i = 0; i < storage.size(); ++i) {
                if (to_bits(storage[i]) != observed[i]) {
                    throw std::runtime_error("portable disagrees with native at workspace word " +
                                             std::to_string(i) + " in " + name);
                }
            }
            ++portable_calls;
            native_compared_words += observed.size();
        }
        if (names.size() != 68u || portable_calls != 68u || stats.positive_cases != 59u ||
            stats.nonpositive_cases != 9u || stats.null_cases != 5u || stats.nonnull_cases != 63u ||
            stats.alias_cases != 3u || stats.workspace_words != 8333u || stats.max_workspace != 1325u ||
            stats.changed_words != 3753u || stats.guard_words != 2176u ||
            stats.prefix_changed != 1970u || stats.interpolated_cases != 43u ||
            stats.interpolation_writes != 1783u || stats.interpolation_changed != 1783u ||
            stats.product_wraps != 171u || stats.sum_wraps != 167u ||
            stats.negative_quotients != 96u || stats.max_count != 641u ||
            stats.r9_values.size() != 9u || native_compared_words != 8333u ||
            supported_nonpositive_calls != 9u) {
            throw std::runtime_error("frozen evidence/tally invariant failed");
        }

        const std::vector<std::int32_t> seed = {
            -9, -2, 11, -4, -6, 23, -5, -6, -7, -8, 3, -2, 7, -1, 5, -6, 9, -4, 2, -3};
        std::size_t invalid = 0u;
        auto reject = [&](std::int32_t *a, std::int32_t *b, std::int32_t count,
                          const std::vector<std::int32_t> &snapshot, std::vector<std::int32_t> &storage) {
            const bool refused = !vibra::portable::fill_interpolated_axis_gap_i32(a, b, count);
            if (refused && storage == snapshot) ++invalid;
        };
        {
            std::vector<std::int32_t> a = seed, b = seed;
            const auto snapshot_a = a, snapshot_b = b;
            reject(nullptr, b.data(), 4, snapshot_b, b);
            if (a != snapshot_a) throw std::runtime_error("null-a rejection modified unrelated storage");
            reject(a.data(), nullptr, 4, snapshot_a, a);
            if (b != snapshot_b) throw std::runtime_error("null-b rejection modified unrelated storage");
            auto both = seed;
            reject(nullptr, nullptr, 1, seed, both);
            auto same = seed;
            reject(same.data(), same.data(), std::numeric_limits<std::int32_t>::min(), seed, same);
        }
        {
            auto overlap = seed;
            auto snapshot = overlap;
            reject(overlap.data(), overlap.data() + 1, 4, snapshot, overlap);
            snapshot = overlap;
            reject(overlap.data() + 2, overlap.data(), 4, snapshot, overlap);
            snapshot = overlap;
            reject(overlap.data(), overlap.data() + 4, 5, snapshot, overlap);
        }
        {
            std::array<std::int32_t, 20> unaligned = {};
            for (std::size_t i = 0; i < unaligned.size(); ++i) unaligned[i] = seed[i];
            const auto snapshot = unaligned;
            auto *bytes = reinterpret_cast<unsigned char *>(unaligned.data());
            const bool a_bad = !vibra::portable::fill_interpolated_axis_gap_i32(
                reinterpret_cast<std::int32_t *>(bytes + 1u), unaligned.data(), 4);
            if (a_bad && unaligned == snapshot) ++invalid;
            const bool b_bad = !vibra::portable::fill_interpolated_axis_gap_i32(
                unaligned.data(), reinterpret_cast<std::int32_t *>(bytes + 1u), 4);
            if (b_bad && unaligned == snapshot) ++invalid;
            const bool same_bad = !vibra::portable::fill_interpolated_axis_gap_i32(
                reinterpret_cast<std::int32_t *>(bytes + 1u),
                reinterpret_cast<std::int32_t *>(bytes + 1u), 4);
            if (same_bad && unaligned == snapshot) ++invalid;
        }
        if (invalid != 10u) throw std::runtime_error("invalid-contract rejection/tally failed");

        std::array<std::int32_t, 8> adjacent = {-9, -2, 11, -4, -3, -4, 19, -5};
        if (!vibra::portable::fill_interpolated_axis_gap_i32(adjacent.data(), adjacent.data() + 4, 4))
            throw std::runtime_error("adjacent disjoint arrays rejected");
        const std::array<std::int32_t, 8> adjacent_expected = {11, 11, 11, -4, 19, 19, 19, -5};
        if (adjacent != adjacent_expected) throw std::runtime_error("adjacent disjoint algebra failed");

        std::cout << "PASS upstream_interior_gap rows=" << names.size()
                  << " portable_calls=" << portable_calls
                  << " positive_cases=" << stats.positive_cases
                  << " nonpositive_cases=" << stats.nonpositive_cases
                  << " supported_nonpositive_calls=" << supported_nonpositive_calls
                  << " null_cases=" << stats.null_cases
                  << " nonnull_cases=" << stats.nonnull_cases
                  << " alias_cases=" << stats.alias_cases
                  << " exact_workspace_words=" << native_compared_words
                  << " maximum_workspace_words=" << stats.max_workspace
                  << " changed_words=" << stats.changed_words
                  << " guard_words_preserved=" << stats.guard_words
                  << " prefix_changed_words=" << stats.prefix_changed
                  << " interpolated_cases=" << stats.interpolated_cases
                  << " interpolation_writes=" << stats.interpolation_writes
                  << " interpolation_changed_words=" << stats.interpolation_changed
                  << " product_truncations=" << stats.product_wraps
                  << " numerator_truncations=" << stats.sum_wraps
                  << " negative_quotients=" << stats.negative_quotients
                  << " maximum_count=" << stats.max_count
                  << " distinct_unused_r9=" << stats.r9_values.size()
                  << " invalid_contracts=" << invalid << "/10"
                  << " disjoint_adjacent_algebra=true all_exact=true\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL upstream_interior_gap " << error.what() << '\n';
        return 1;
    }
}
