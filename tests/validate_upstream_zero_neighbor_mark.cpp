#include "vibra/zero_neighbor_mark.hpp"

#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <new>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// Allocation-failure injection is local to this validator. It replaces only
// the program's global allocation functions; the public module has no hook.
namespace allocation_probe {
bool fail_next_allocations = false;
}

void* operator new(std::size_t size) {
    if (allocation_probe::fail_next_allocations) {
        throw std::bad_alloc();
    }
    void* pointer = std::malloc(size == 0 ? 1 : size);
    if (pointer == nullptr) {
        throw std::bad_alloc();
    }
    return pointer;
}

void* operator new[](std::size_t size) {
    return ::operator new(size);
}

void operator delete(void* pointer) noexcept {
    std::free(pointer);
}

void operator delete[](void* pointer) noexcept {
    std::free(pointer);
}

void operator delete(void* pointer, std::size_t) noexcept {
    std::free(pointer);
}

void operator delete[](void* pointer, std::size_t) noexcept {
    std::free(pointer);
}

namespace {

using vibra::portable::mark_zero_neighbor_i32;

static_assert(
    noexcept(mark_zero_neighbor_i32(nullptr, 0, 0)),
    "formal API must be noexcept");

constexpr std::int32_t kGuard = INT32_C(-1515870886);  // 0xA5A5A55A
constexpr std::size_t kGuardWords = 16;
constexpr std::uint64_t kFnvOffset = UINT64_C(0xCBF29CE484222325);
constexpr std::uint64_t kFnvPrime = UINT64_C(0x100000001B3);
constexpr std::uint64_t kFnvMask = UINT64_C(0xFFFFFFFFFFFFFFFF);

std::size_t g_checks = 0;

class TestFailure : public std::runtime_error {
public:
    explicit TestFailure(const std::string& message) : std::runtime_error(message) {}
};

[[noreturn]] void fail(const std::string& message) {
    throw TestFailure(message);
}

void expect(bool condition, const std::string& message) {
    ++g_checks;
    if (!condition) {
        fail(message);
    }
}

struct Fnv64 {
    std::uint64_t state = kFnvOffset;
    std::uint64_t prime = kFnvPrime;
    std::uint64_t mask = kFnvMask;

    void add_values(const std::int32_t* values, std::size_t count) {
        for (std::size_t index = 0; index < count; ++index) {
            const std::uint32_t word = static_cast<std::uint32_t>(values[index]);
            for (int shift = 0; shift < 32; shift += 8) {
                const std::uint32_t byte = (word >> shift) & UINT32_C(0xFF);
                state ^= static_cast<std::uint64_t>(byte);
                state = (state * prime) & mask;
            }
        }
    }
};

std::vector<std::int32_t> snapshot_reference(
    const std::vector<std::int32_t>& original, int width, int height) {
    // Deliberately simple independent model: every decision reads original.
    std::vector<std::int32_t> output(original);
    if (width < 3 || height < 3) {
        return output;
    }
    for (int y = 1; y < height - 1; ++y) {
        for (int x = 1; x < width - 1; ++x) {
            const std::size_t index =
                static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
                static_cast<std::size_t>(x);
            if (original[index] != 0) {
                continue;
            }
            const bool live_neighbor =
                original[index - 1] != 0 ||
                original[index + 1] != 0 ||
                original[index - static_cast<std::size_t>(width)] != 0 ||
                original[index + static_cast<std::size_t>(width)] != 0;
            if (live_neighbor) {
                output[index] = 128;
            }
        }
    }
    return output;
}

std::vector<std::int32_t> parse_pattern(
    const char* const rows[5], int width, int height) {
    expect(width == 5 && height == 5, "pattern helper expects a 5x5 example");
    std::vector<std::int32_t> values(25, 0);
    for (int y = 0; y < 5; ++y) {
        const std::string line(rows[y]);
        expect(line.size() == 5, "hand pattern row width");
        for (int x = 0; x < 5; ++x) {
            const char glyph = line[static_cast<std::size_t>(x)];
            std::int32_t value = 0;
            if (glyph == 'M') {
                value = 128;
            } else if (glyph == 'S') {
                value = 1;
            } else if (glyph != '.') {
                fail("hand pattern glyph");
            }
            values[static_cast<std::size_t>(y * 5 + x)] = value;
        }
    }
    return values;
}

void test_builtin_examples() {
    // Manually derived synchronous dilation of one center source on 5x5.
    // '.'=0, 'M'=128, 'S'=1. The outer ring is never written. Round 2 fills
    // all eight remaining interior cells; every later round is a fixed point.
    const char* const five_by_five[6][5] = {
        {".....", ".....", "..S..", ".....", "....."},
        {".....", "..M..", ".MSM.", "..M..", "....."},
        {".....", ".MMM.", ".MSM.", ".MMM.", "....."},
        {".....", ".MMM.", ".MSM.", ".MMM.", "....."},
        {".....", ".MMM.", ".MSM.", ".MMM.", "....."},
        {".....", ".MMM.", ".MSM.", ".MMM.", "....."},
    };
    std::vector<std::int32_t> actual = parse_pattern(five_by_five[0], 5, 5);
    std::vector<std::int32_t> previous = actual;
    for (int round = 1; round <= 5; ++round) {
        const bool ok = mark_zero_neighbor_i32(actual.data(), 5, 5);
        expect(ok, "5x5 hand example return value at round " + std::to_string(round));
        const std::vector<std::int32_t> wanted =
            parse_pattern(five_by_five[round], 5, 5);
        expect(actual == wanted,
               "5x5 hand example differs at round " + std::to_string(round));
        expect(snapshot_reference(previous, 5, 5) == wanted,
               "5x5 independent snapshot differs from hand pattern at round " +
                   std::to_string(round));
        if (round == 2) {
            expect(actual[12] == 1, "5x5 original source stays exactly 1");
            expect(actual[0] == 0 && actual[4] == 0 &&
                   actual[20] == 0 && actual[24] == 0,
                   "5x5 border corners remain zero even after interior saturation");
        }
        if (round >= 3) {
            expect(actual == previous,
                   "5x5 every round after the second is a fixed point");
        }
        previous = actual;
    }

    // Closed-form hand calculation for an 11x11 board: the border remains
    // zero. Among interior cells, after round r, center=1 and Manhattan
    // distance 1..r = 128. The interior 9x9 is full at round 8. Per-round
    // additions are 4,8,12,16,16,12,8,4,0,0,0 once boundary clipping starts.
    std::vector<std::int32_t> board(121, 0);
    board[60] = 1;
    std::vector<std::int32_t> before = board;
    const std::size_t hand_changes[12] = {
        0, 4, 8, 12, 16, 16, 12, 8, 4, 0, 0, 0,
    };
    for (int round = 1; round <= 11; ++round) {
        const bool ok = mark_zero_neighbor_i32(board.data(), 11, 11);
        expect(ok, "11x11 repeated return value at round " + std::to_string(round));
        std::vector<std::int32_t> wanted(121, 0);
        for (int y = 0; y < 11; ++y) {
            for (int x = 0; x < 11; ++x) {
                const int dx = x >= 5 ? x - 5 : 5 - x;
                const int dy = y >= 5 ? y - 5 : 5 - y;
                const int distance = dx + dy;
                const std::size_t index = static_cast<std::size_t>(y * 11 + x);
                const bool border = x == 0 || x == 10 || y == 0 || y == 10;
                wanted[index] = border ? 0 :
                    (distance == 0 ? 1 : (distance <= round ? 128 : 0));
            }
        }
        expect(board == wanted,
               "11x11 Manhattan hand formula at round " + std::to_string(round));
        expect(board == snapshot_reference(before, 11, 11),
               "11x11 independent snapshot at round " + std::to_string(round));
        std::size_t changed = 0;
        for (std::size_t index = 0; index < board.size(); ++index) {
            changed += before[index] != board[index] ? 1U : 0U;
        }
        expect(changed == hand_changes[round],
               "11x11 per-round hand-counted new cells at round " +
                   std::to_string(round));
        if (round >= 8) {
            for (std::size_t index = 0; index < board.size(); ++index) {
                const int x = static_cast<int>(index % 11);
                const int y = static_cast<int>(index / 11);
                const bool border = x == 0 || x == 10 || y == 0 || y == 10;
                const std::int32_t value = border ? 0 : (index == 60 ? 1 : 128);
                expect(board[index] == value,
                       "11x11 interior saturated, border untouched at round " +
                           std::to_string(round));
            }
        }
        if (round >= 9) {
            expect(changed == 0, "11x11 rounds after full interior growth are fixed points");
        }
        before = board;
    }

    // INT32_MIN is a nonzero source; neighboring nonbinary values stay exact.
    std::vector<std::int32_t> edge_case = {
        0, std::numeric_limits<std::int32_t>::min(), 0, 0, 0,
        0, 0, -17, 0, 0,
        0, 42, 0, 0, 0,
        0, 0, 0, std::numeric_limits<std::int32_t>::max(), 0,
        0, 0, 0, 0, 0,
    };
    const std::vector<std::int32_t> original = edge_case;
    const std::vector<std::int32_t> wanted = snapshot_reference(original, 5, 5);
    expect(mark_zero_neighbor_i32(edge_case.data(), 5, 5),
           "nonbinary/INT32_MIN built-in return");
    expect(edge_case == wanted, "nonbinary/INT32_MIN built-in values");
    expect(edge_case[0] == 0 && edge_case[2] == 0 &&
           edge_case[6] == 128 && edge_case[12] == 128 &&
           edge_case[8] == 128 && edge_case[13] == 128 &&
           edge_case[16] == 128 && edge_case[17] == 128 &&
           edge_case[7] == -17 && edge_case[11] == 42 &&
           edge_case[1] == std::numeric_limits<std::int32_t>::min() &&
           edge_case[18] == std::numeric_limits<std::int32_t>::max(),
           "nonbinary/INT32_MIN built-in exact preservation");
}

void test_contract_and_allocation() {
    std::vector<std::int32_t> storage(32, kGuard);
    for (std::size_t index = kGuardWords; index < kGuardWords + 10; ++index) {
        storage[index] = index % 2 == 0 ? 0 : -31;
    }
    const std::vector<std::int32_t> pristine = storage;
    std::int32_t* const data = storage.data() + kGuardWords;

    const auto rejected_unchanged = [&](int width, int height, const char* label) {
        const bool result = mark_zero_neighbor_i32(data, width, height);
        expect(!result, std::string("invalid call must return false: ") + label);
        expect(storage == pristine, std::string("invalid call modified memory: ") + label);
    };
    rejected_unchanged(-1, 5, "negative width");
    rejected_unchanged(5, -1, "negative height");
    rejected_unchanged(-1, -1, "both negative");
    rejected_unchanged(-2147483647 - 1, 0, "INT32_MIN width");
    rejected_unchanged(0, -2147483647 - 1, "INT32_MIN height");
    rejected_unchanged(65536, 32768, "product 2^31 overflows int32");
    rejected_unchanged(65536, 32769, "product above 2^31");
    rejected_unchanged(46341, 46341, "square product overflow");
    rejected_unchanged(2147483647, 2, "INT32_MAX times two");
    rejected_unchanged(2147483647, 2147483647, "INT32_MAX squared");

    expect(!mark_zero_neighbor_i32(nullptr, 3, 3), "null positive 3x3 must fail");
    expect(!mark_zero_neighbor_i32(nullptr, 2, 2), "null positive narrow must fail");
    expect(!mark_zero_neighbor_i32(nullptr, 1, 7), "null positive 1x7 must fail");
    expect(!mark_zero_neighbor_i32(nullptr, 2147483647, 1),
           "null with positive product must fail before narrow shortcut");
    expect(!mark_zero_neighbor_i32(nullptr, 1, 2147483647),
           "null with positive transposed product must fail");
    expect(storage == pristine, "null rejections leave surrounding storage untouched");

    // Zero elements are valid even with a null pointer. Set the probe first:
    // a true result proves these paths performed no dynamic allocation.
    allocation_probe::fail_next_allocations = true;
    const bool zero_square = mark_zero_neighbor_i32(nullptr, 0, 0);
    const bool zero_width = mark_zero_neighbor_i32(nullptr, 0, 2147483647);
    const bool zero_height = mark_zero_neighbor_i32(nullptr, 2147483647, 0);
    const bool narrow_w1 = mark_zero_neighbor_i32(data, 1, 7);
    const bool narrow_w2 = mark_zero_neighbor_i32(data, 2, 5);
    const bool narrow_h1 = mark_zero_neighbor_i32(data, 7, 1);
    const bool narrow_h2 = mark_zero_neighbor_i32(data, 5, 2);
    allocation_probe::fail_next_allocations = false;
    expect(zero_square && zero_width && zero_height,
           "zero-element shapes succeed without allocating");
    expect(narrow_w1 && narrow_w2 && narrow_h1 && narrow_h2,
           "narrow shapes succeed without allocating");
    expect(storage == pristine, "zero/narrow success leaves every word untouched");

    expect(!mark_zero_neighbor_i32(nullptr, -1, 0),
           "negative width precedes zero-element allowance");
    expect(!mark_zero_neighbor_i32(nullptr, 0, -1),
           "negative height precedes zero-element allowance");

    // Force the snapshot allocation to throw. The real caller buffer (including
    // guards) must remain byte-for-byte unchanged, and a later call must work.
    const char* const first_round[5] = {
        ".....", "..M..", ".MSM.", "..M..", ".....",
    };
    const char* const source_board[5] = {
        ".....", ".....", "..S..", ".....", ".....",
    };
    const std::vector<std::int32_t> input = parse_pattern(source_board, 5, 5);
    const std::vector<std::int32_t> wanted = parse_pattern(first_round, 5, 5);
    std::vector<std::int32_t> guarded(25 + 2 * kGuardWords, kGuard);
    for (std::size_t index = 0; index < input.size(); ++index) {
        guarded[kGuardWords + index] = input[index];
    }
    const std::vector<std::int32_t> pre_failure = guarded;
    std::int32_t* const board = guarded.data() + kGuardWords;

    allocation_probe::fail_next_allocations = true;
    const bool failed = mark_zero_neighbor_i32(board, 5, 5);
    allocation_probe::fail_next_allocations = false;
    expect(!failed, "injected snapshot allocation failure returns false");
    expect(guarded == pre_failure,
           "allocation failure occurs before every caller-visible write/guard");

    expect(mark_zero_neighbor_i32(board, 5, 5),
           "same call succeeds after allocation failure is cleared");
    std::vector<std::int32_t> board_values(board, board + 25);
    expect(board_values == wanted, "allocator-failure retry produces native round-one pattern");
    for (std::size_t index = 0; index < guarded.size(); ++index) {
        const bool in_data = index >= kGuardWords && index < kGuardWords + 25;
        if (!in_data) {
            expect(guarded[index] == kGuard,
                   "successful call preserves left/right guard words");
        }
    }
}

enum class Kind { Vector, Guard, Bundle };

struct Row {
    std::size_t line = 0;
    Kind kind = Kind::Vector;
    std::string id;
    std::string source;
    int width = 0;
    int height = 0;
    int calls = 0;
    int masks = 0;
    int expected_changed = 0;
    int changed_masks = 0;
    std::uint64_t expected_fnv = 0;
    std::vector<std::int32_t> input;
    std::vector<std::int32_t> expected;
};

int parse_nonnegative(const std::string& text, const std::string& label,
                      std::size_t line) {
    int value = 0;
    if (text.empty()) {
        fail("empty integer for " + label + " at TSV line " + std::to_string(line));
    }
    const char* first = text.data();
    const char* last = first + text.size();
    const auto result = std::from_chars(first, last, value, 10);
    if (result.ec != std::errc() || result.ptr != last || value < 0) {
        fail("bad nonnegative integer for " + label + " at TSV line " +
             std::to_string(line));
    }
    return value;
}

std::uint64_t parse_hex64(const std::string& text, const std::string& label,
                          std::size_t line) {
    if (text.size() != 16) {
        fail("FNV field is not 16 hex digits for " + label + " at TSV line " +
             std::to_string(line));
    }
    std::uint64_t value = 0;
    for (char glyph : text) {
        std::uint64_t digit = 0;
        if (glyph >= '0' && glyph <= '9') {
            digit = static_cast<std::uint64_t>(glyph - '0');
        } else if (glyph >= 'a' && glyph <= 'f') {
            digit = static_cast<std::uint64_t>(glyph - 'a' + 10);
        } else {
            fail("FNV field has a non-lowercase-hex glyph at TSV line " +
                 std::to_string(line));
        }
        value = (value << 4) | digit;
    }
    return value;
}

std::vector<std::int32_t> decode_values(
    const std::string& text, const std::string& label, std::size_t line) {
    if (text.size() % 8 != 0) {
        fail("raw int32 hex length is not a multiple of eight for " + label +
             " at TSV line " + std::to_string(line));
    }
    std::vector<std::int32_t> values;
    values.reserve(text.size() / 8);
    for (std::size_t offset = 0; offset < text.size(); offset += 8) {
        std::uint32_t word = 0;
        // Each four-byte raw word occupies eight hex digits, least-significant
        // byte first. Within each byte, textual hex keeps high nibble first.
        for (std::size_t byte_index = 0; byte_index < 4; ++byte_index) {
            std::uint32_t byte = 0;
            for (std::size_t half = 0; half < 2; ++half) {
                const char glyph = text[offset + byte_index * 2 + half];
                std::uint32_t digit = 0;
                if (glyph >= '0' && glyph <= '9') {
                    digit = static_cast<std::uint32_t>(glyph - '0');
                } else if (glyph >= 'a' && glyph <= 'f') {
                    digit = static_cast<std::uint32_t>(glyph - 'a' + 10);
                } else {
                    fail("non-lowercase-hex data at TSV line " + std::to_string(line));
                }
                byte = (byte << 4) | digit;
            }
            word |= byte << (static_cast<std::uint32_t>(byte_index) * 8U);
        }
        if (word <= UINT32_C(0x7FFFFFFF)) {
            values.push_back(static_cast<std::int32_t>(word));
        } else {
            const std::uint32_t magnitude = (~word) & UINT32_C(0xFFFFFFFF);
            values.push_back(-static_cast<std::int32_t>(magnitude) - 1);
        }
    }
    return values;
}

std::vector<std::string> split_tabs(const std::string& line) {
    std::vector<std::string> fields;
    std::size_t begin = 0;
    for (;;) {
        const std::size_t tab = line.find('\t', begin);
        if (tab == std::string::npos) {
            fields.push_back(line.substr(begin));
            return fields;
        }
        fields.push_back(line.substr(begin, tab - begin));
        begin = tab + 1;
    }
}

std::vector<Row> read_frozen(const std::string& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream.is_open()) {
        fail("cannot open frozen TSV: " + path);
    }
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(stream, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        lines.push_back(line);
    }
    if (!stream.eof()) {
        fail("I/O error reading frozen TSV");
    }
    const std::array<const char*, 12> columns = {
        "kind", "id", "width", "height", "calls", "masks", "expected_changed",
        "changed_masks", "fnv1a64", "input_hex", "expected_hex", "native_source",
    };
    if (lines.empty()) {
        fail("empty frozen TSV");
    }
    const std::vector<std::string> header = split_tabs(lines[0]);
    if (header.size() != columns.size()) {
        fail("frozen TSV header column count");
    }
    for (std::size_t index = 0; index < columns.size(); ++index) {
        if (header[index] != columns[index]) {
            fail("frozen TSV header mismatch at column " + std::to_string(index));
        }
    }
    std::vector<Row> rows;
    std::unordered_set<std::string> ids;
    for (std::size_t line_number = 1; line_number < lines.size(); ++line_number) {
        if (lines[line_number].empty()) {
            fail("blank frozen TSV line " + std::to_string(line_number + 1));
        }
        const std::vector<std::string> fields = split_tabs(lines[line_number]);
        if (fields.size() != columns.size()) {
            fail("frozen TSV field count at line " + std::to_string(line_number + 1));
        }
        Row row;
        row.line = line_number + 1;
        if (fields[0] == "vector") {
            row.kind = Kind::Vector;
        } else if (fields[0] == "guard") {
            row.kind = Kind::Guard;
        } else if (fields[0] == "bundle") {
            row.kind = Kind::Bundle;
        } else {
            fail("unknown frozen row kind at line " + std::to_string(row.line));
        }
        row.id = fields[1];
        row.source = fields[11];
        if (row.id.empty() || row.source.empty() || !ids.insert(row.id).second) {
            fail("empty/duplicate frozen id or empty source at line " +
                 std::to_string(row.line));
        }
        row.width = parse_nonnegative(fields[2], "width", row.line);
        row.height = parse_nonnegative(fields[3], "height", row.line);
        row.expected_fnv = parse_hex64(fields[8], "fnv1a64", row.line);
        if (row.kind == Kind::Bundle) {
            if (fields[4] != "-" || fields[9] != "-" || fields[10] != "-") {
                fail("bundle row must use '-' for calls/input/expected at line " +
                     std::to_string(row.line));
            }
            row.masks = parse_nonnegative(fields[5], "masks", row.line);
            row.expected_changed =
                parse_nonnegative(fields[6], "expected_changed", row.line);
            row.changed_masks =
                parse_nonnegative(fields[7], "changed_masks", row.line);
            if (row.masks <= 0 || row.width <= 0 || row.height <= 0) {
                fail("bundle dimensions/mask count must be positive");
            }
            if (row.source != "evidence/cases/" + row.id + ".out.bin") {
                fail("unexpected bundle provenance path at line " +
                     std::to_string(row.line));
            }
        } else {
            if (fields[5] != "-" || fields[7] != "-") {
                fail("vector row must use '-' for masks/changed_masks at line " +
                     std::to_string(row.line));
            }
            row.calls = parse_nonnegative(fields[4], "calls", row.line);
            row.expected_changed =
                parse_nonnegative(fields[6], "expected_changed", row.line);
            if (row.calls <= 0) {
                fail("vector calls must be positive at line " +
                     std::to_string(row.line));
            }
            const std::uint64_t product =
                static_cast<std::uint64_t>(row.width) *
                static_cast<std::uint64_t>(row.height);
            if (product > static_cast<std::uint64_t>(INT32_MAX)) {
                fail("frozen vector product exceeds int32");
            }
            row.input = decode_values(fields[9], "input_hex", row.line);
            row.expected = decode_values(fields[10], "expected_hex", row.line);
            if (row.input.size() != static_cast<std::size_t>(product) ||
                row.expected.size() != static_cast<std::size_t>(product)) {
                fail("frozen vector data length differs from width*height at line " +
                     std::to_string(row.line));
            }
            if (row.source != "evidence/cases/" + row.id + ".out.bin" &&
                row.source.rfind("evidence/cases/exhaustive_", 0) != 0) {
                fail("unexpected vector provenance path at line " +
                     std::to_string(row.line));
            }
        }
        rows.push_back(row);
    }
    return rows;
}

struct BundleExpectation {
    const char* id;
    int width;
    int height;
    int masks;
    int total_changes;
    int changed_masks;
    std::uint64_t fnv;
};

void validate_frozen(const std::string& path) {
    const std::vector<Row> rows = read_frozen(path);
    expect(rows.size() == 101, "frozen TSV must contain exactly 101 data rows");

    const BundleExpectation bundle_expectations[] = {
        {"exhaustive_3x3", 3, 3, 512, 240, 240, UINT64_C(0xd3e649003b0ccb25)},
        {"exhaustive_3x4", 3, 4, 4096, 3840, 3056, UINT64_C(0x5be673e6dbdb5525)},
        {"exhaustive_4x4", 4, 4, 65536, 122880, 61424, UINT64_C(0xa5a07ab782b84925)},
    };
    const char* const regular_ids[35] = {
        "edge_0x0", "edge_0x7", "edge_7x0", "edge_1x1", "edge_1x7", "edge_7x1",
        "edge_2x2", "edge_2x7", "edge_7x2", "single_center_3x3",
        "single_corner_3x3", "top_edge_source_5x5", "left_edge_source_5x5",
        "bottom_edge_source_5x5", "isolated_128_5x5", "isolated_intmin_6x6",
        "smoke_6x5", "mixed_layout_7x5", "stripes_nonbinary_6x6", "all_nonzero_4x4",
        "all_zero_6x8", "growth_after1_11x11", "growth_after2_11x11",
        "growth_after3_11x11", "random_sparse_3x9", "random_sparse_4x4",
        "random_sparse_5x7", "random_dense_8x8", "random_sparse_9x3",
        "random_sparse_16x16", "random_sparse_31x17", "random_dense_16x16",
        "random_sparse_64x48", "random_sparse_320x240", "random_all_nonzero_7x5",
    };
    std::unordered_map<std::string, Kind> kinds;
    for (const Row& row : rows) {
        kinds[row.id] = row.kind;
    }
    for (const char* id : regular_ids) {
        const auto found = kinds.find(id);
        if (std::string(id) == "random_sparse_320x240") {
            expect(found == kinds.end(), "huge random capture is intentionally omitted");
        } else {
            expect(found != kinds.end() && found->second == Kind::Vector,
                   std::string("missing frozen ordinary vector ") + id);
        }
    }
    expect(kinds.find("guard_head_6x5") != kinds.end() &&
           kinds.at("guard_head_6x5") == Kind::Guard,
           "missing head guard native vector");
    expect(kinds.find("guard_tail_6x5") != kinds.end() &&
           kinds.at("guard_tail_6x5") == Kind::Guard,
           "missing tail guard native vector");

    std::size_t vector_rows = 0;
    std::size_t guard_rows = 0;
    std::size_t bundle_rows = 0;
    std::size_t calls = 0;
    std::size_t cells_per_call = 0;
    std::size_t final_changed = 0;
    std::size_t sample_3x3 = 0;
    std::size_t sample_3x4 = 0;
    std::size_t sample_4x4 = 0;
    std::uint64_t bundle_masks_checked = 0;
    std::uint64_t bundle_changed_masks = 0;
    std::uint64_t bundle_changed_cells = 0;

    for (const Row& row : rows) {
        if (row.kind == Kind::Bundle) {
            bool matched = false;
            BundleExpectation expected{};
            for (const BundleExpectation& candidate : bundle_expectations) {
                if (row.id == candidate.id) {
                    matched = true;
                    expected = candidate;
                    break;
                }
            }
            expect(matched, "unexpected frozen bundle id " + row.id);
            expect(row.width == expected.width && row.height == expected.height &&
                   row.masks == expected.masks &&
                   row.expected_changed == expected.total_changes &&
                   row.changed_masks == expected.changed_masks &&
                   row.expected_fnv == expected.fnv,
                   "bundle digest metadata differs from native oracle constants: " + row.id);
            ++bundle_rows;

            const std::size_t bit_count =
                static_cast<std::size_t>(row.width) * static_cast<std::size_t>(row.height);
            expect(bit_count <= 16, "bundle bits exceed compact enumerator");
            std::vector<std::int32_t> guarded(bit_count + 2 * kGuardWords, kGuard);
            std::int32_t* const data = guarded.data() + kGuardWords;
            std::uint64_t actual_changed_masks = 0;
            std::uint64_t actual_changed_cells = 0;
            Fnv64 outputs;
            for (int mask = 0; mask < expected.masks; ++mask) {
                std::vector<std::int32_t> input(bit_count, 0);
                for (std::size_t bit = 0; bit < bit_count; ++bit) {
                    input[bit] = ((static_cast<unsigned int>(mask) >> bit) & 1U) != 0 ? 1 : 0;
                    data[bit] = input[bit];
                }
                const bool ok = mark_zero_neighbor_i32(data, row.width, row.height);
                expect(ok, "portable bundle call returned false: " + row.id +
                            " mask " + std::to_string(mask));
                const std::vector<std::int32_t> model =
                    snapshot_reference(input, row.width, row.height);
                bool changed = false;
                for (std::size_t bit = 0; bit < bit_count; ++bit) {
                    expect(data[bit] == model[bit],
                           "portable/reference bundle mismatch: " + row.id +
                               " mask " + std::to_string(mask) +
                               " cell " + std::to_string(bit));
                    if (data[bit] != input[bit]) {
                        changed = true;
                        ++actual_changed_cells;
                    }
                }
                if (changed) {
                    ++actual_changed_masks;
                }
                outputs.add_values(data, bit_count);
                for (std::size_t guard = 0; guard < kGuardWords; ++guard) {
                    expect(guarded[guard] == kGuard &&
                           guarded[kGuardWords + bit_count + guard] == kGuard,
                           "portable bundle changed guard words: " + row.id);
                }
            }
            expect(actual_changed_masks == static_cast<std::uint64_t>(expected.changed_masks),
                   "portable bundle changed-mask count: " + row.id);
            expect(actual_changed_cells == static_cast<std::uint64_t>(expected.total_changes),
                   "portable bundle changed-cell count: " + row.id);
            expect(outputs.state == expected.fnv,
                   "portable whole-bundle FNV differs from native oracle hash: " + row.id);
            bundle_masks_checked += static_cast<std::uint64_t>(expected.masks);
            bundle_changed_masks += actual_changed_masks;
            bundle_changed_cells += actual_changed_cells;
            continue;
        }

        if (row.kind == Kind::Guard) {
            ++guard_rows;
        } else {
            ++vector_rows;
            if (row.id.rfind("exh_", 0) == 0) {
                if (row.width == 3 && row.height == 3) {
                    ++sample_3x3;
                } else if (row.width == 3 && row.height == 4) {
                    ++sample_3x4;
                } else if (row.width == 4 && row.height == 4) {
                    ++sample_4x4;
                } else {
                    fail("unexpected exhaustive sample shape: " + row.id);
                }
                expect(row.calls == 1, "exhaustive sample must be one call");
                expect(row.source.rfind(
                           "evidence/cases/exhaustive_" + std::to_string(row.width) +
                               "x" + std::to_string(row.height) + ".out.bin#mask=",
                           0) == 0,
                       "sample provenance path: " + row.id);
            }
        }
        calls += static_cast<std::size_t>(row.calls);
        const std::size_t cell_count = row.input.size();
        cells_per_call += cell_count * static_cast<std::size_t>(row.calls);

        Fnv64 native_fnv;
        native_fnv.add_values(row.expected.data(), row.expected.size());
        expect(native_fnv.state == row.expected_fnv,
               "recorded native FNV does not describe expected bytes: " + row.id);

        std::vector<std::int32_t> guarded(cell_count + 2 * kGuardWords, kGuard);
        for (std::size_t index = 0; index < cell_count; ++index) {
            guarded[kGuardWords + index] = row.input[index];
        }
        std::int32_t* const data = guarded.data() + kGuardWords;
        std::vector<std::int32_t> model = row.input;
        for (int round = 1; round <= row.calls; ++round) {
            const bool ok = mark_zero_neighbor_i32(data, row.width, row.height);
            expect(ok, "portable rejected valid frozen row " + row.id +
                        " round " + std::to_string(round));
            model = snapshot_reference(model, row.width, row.height);
            for (std::size_t index = 0; index < cell_count; ++index) {
                expect(data[index] == model[index],
                       "portable/reference diverged: " + row.id +
                           " round " + std::to_string(round) +
                           " cell " + std::to_string(index));
            }
            for (std::size_t guard = 0; guard < kGuardWords; ++guard) {
                expect(guarded[guard] == kGuard &&
                       guarded[kGuardWords + cell_count + guard] == kGuard,
                       "portable changed guard words: " + row.id +
                           " round " + std::to_string(round));
            }
        }
        const std::vector<std::int32_t> actual(data, data + cell_count);
        expect(actual == row.expected,
               "final portable output differs from frozen native output: " + row.id);
        std::size_t changed = 0;
        for (std::size_t index = 0; index < cell_count; ++index) {
            changed += row.input[index] != actual[index] ? 1U : 0U;
        }
        expect(changed == static_cast<std::size_t>(row.expected_changed),
               "frozen changed count mismatch: " + row.id);
        final_changed += changed;
        Fnv64 portable_fnv;
        portable_fnv.add_values(actual.data(), actual.size());
        expect(portable_fnv.state == row.expected_fnv,
               "portable output FNV differs from native FNV: " + row.id);
    }

    expect(vector_rows == 96 && guard_rows == 2 && bundle_rows == 3,
           "frozen kind tallies must be vector=96 guard=2 bundle=3");
    expect(sample_3x3 == 16 && sample_3x4 == 21 && sample_4x4 == 25,
           "exhaustive representative sample tallies 16/21/25");
    expect(calls == 101 && cells_per_call == 6263 && final_changed == 650,
           "frozen vector replay tallies calls=101 cells/call=6263 changed=650");
    expect(bundle_masks_checked == UINT64_C(70144) &&
           bundle_changed_masks == UINT64_C(64720) &&
           bundle_changed_cells == UINT64_C(126960),
           "exhaustive portable tallies masks=70144 changed_masks=64720 cells=126960");

    std::cout << "PASS staged_upstream_zero_neighbor_mark"
              << " frozen_vectors=" << (vector_rows + guard_rows)
              << " guards=" << guard_rows
              << " vector_rows=" << vector_rows
              << " frozen_calls=" << calls
              << " cells_per_call=" << cells_per_call
              << " final_changed=" << final_changed
              << " exhaustive_samples=" << (sample_3x3 + sample_3x4 + sample_4x4)
              << " bundles=" << bundle_rows
              << " bundle_masks=" << bundle_masks_checked
              << " bundle_changed_masks=" << bundle_changed_masks
              << " bundle_changed_cells=" << bundle_changed_cells
              << " total_expect_checks=" << g_checks << "\n";
}

}  // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 2) {
            std::cerr << "usage: validate_upstream_zero_neighbor_mark <frozen-native-vectors.tsv>\n";
            return 2;
        }
        test_builtin_examples();
        test_contract_and_allocation();
        const std::size_t builtin_checks = g_checks;
        std::cout << "PASS upstream_zero_neighbor_mark builtin"
                  << " hand_examples=5x5(5_rounds)+11x11(11_rounds)"
                  << " nonbinary_intmin=ok invalid_contract=ok"
                  << " allocation_failure_injection=ok"
                  << " builtin_expect_checks=" << builtin_checks << "\n";
        std::string frozen_path = argv[1];
        std::error_code ec;
        if (std::filesystem::is_directory(frozen_path, ec)) {
            frozen_path += "/native_upstream_zero_neighbor_mark_vectors.tsv";
        }
        validate_frozen(frozen_path);
        return 0;
    } catch (const TestFailure& exc) {
        std::cerr << "FAIL upstream_zero_neighbor_mark: " << exc.what() << "\n";
        return 1;
    } catch (const std::exception& exc) {
        std::cerr << "FAIL upstream_zero_neighbor_mark unexpected exception: "
                  << exc.what() << "\n";
        return 1;
    }
}
