// Standalone C++17 regression validator. No DLL, Win32, or Python dependency.
// Input: one directory argument containing the frozen native observation TSV.

#include "vibra/nonzero_erosion.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>
#include <new>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {

bool g_fail_nothrow_allocations = false;
std::uint64_t g_nothrow_requests = 0;

}  // namespace

// Replaceable allocation functions let the test force the module's private
// snapshot request to return null. All ordinary containers keep working.
void* operator new(std::size_t bytes, const std::nothrow_t&) noexcept {
    ++g_nothrow_requests;
    if (g_fail_nothrow_allocations) return nullptr;
    try {
        return ::operator new(bytes);
    } catch (...) {
        return nullptr;
    }
}

void* operator new[](std::size_t bytes, const std::nothrow_t&) noexcept {
    ++g_nothrow_requests;
    if (g_fail_nothrow_allocations) return nullptr;
    try {
        return ::operator new[](bytes);
    } catch (...) {
        return nullptr;
    }
}

namespace {

using Matrix = std::vector<std::int32_t>;
constexpr std::size_t kGuardWords = 64;
constexpr std::uint32_t kSentinelBits = 0xA5A55A5Au;
constexpr const char* kFrozenName = "native_upstream_nonzero_erosion_vectors.tsv";
constexpr const char* kBaselineSha256 =
    "5b58bde149b27d0d48acae17304d8cd98d67d09cbea929e8b81b6635c3de977f";

std::int32_t from_bits(std::uint32_t bits) {
    std::int32_t value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

const std::int32_t kSentinel = from_bits(kSentinelBits);

[[noreturn]] void fail(const std::string& message) {
    throw std::runtime_error(message);
}

void expect(bool condition, const std::string& message) {
    if (!condition) fail(message);
}

class FailNothrow {
public:
    FailNothrow() : start_(g_nothrow_requests) { g_fail_nothrow_allocations = true; }
    ~FailNothrow() { g_fail_nothrow_allocations = false; }
    FailNothrow(const FailNothrow&) = delete;
    FailNothrow& operator=(const FailNothrow&) = delete;
    std::uint64_t requests() const { return g_nothrow_requests - start_; }

private:
    std::uint64_t start_;
};

std::vector<std::string> read_lines(const std::string& path) {
    std::ifstream input(path, std::ios::binary);
    expect(static_cast<bool>(input), "cannot open frozen vector file: " + path);
    input.seekg(0, std::ios::end);
    const std::streamoff length = input.tellg();
    expect(length > 0, "empty frozen vector file");
    input.seekg(0, std::ios::beg);
    std::string bytes(static_cast<std::size_t>(length), '\0');
    input.read(&bytes[0], static_cast<std::streamsize>(bytes.size()));
    expect(input.good() && static_cast<std::size_t>(input.gcount()) == bytes.size(),
           "short read of frozen vector file");
    expect(bytes.back() == '\n', "frozen file must end with LF");
    for (const char character : bytes) {
        const unsigned char code = static_cast<unsigned char>(character);
        expect(code != 0 && code != '\r' && code < 0x80,
               "frozen file must contain printable ASCII with LF only");
    }
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (start < bytes.size()) {
        const std::size_t end = bytes.find('\n', start);
        expect(end != std::string::npos, "internal LF split error");
        lines.push_back(bytes.substr(start, end - start));
        start = end + 1;
    }
    return lines;
}

std::vector<std::string> split_tabs(const std::string& line) {
    std::vector<std::string> fields;
    std::size_t start = 0;
    for (;;) {
        const std::size_t end = line.find('\t', start);
        if (end == std::string::npos) {
            fields.push_back(line.substr(start));
            return fields;
        }
        fields.push_back(line.substr(start, end - start));
        start = end + 1;
    }
}

std::uint64_t parse_unsigned(const std::string& text, const std::string& where) {
    expect(!text.empty(), where + ": empty unsigned integer");
    expect(text == "0" || text[0] != '0', where + ": leading zero or sign in unsigned integer");
    std::uint64_t value = 0;
    for (const char character : text) {
        expect(character >= '0' && character <= '9', where + ": non-digit");
        const unsigned digit = static_cast<unsigned>(character - '0');
        expect(value <= (std::numeric_limits<std::uint64_t>::max() - digit) / 10,
               where + ": unsigned overflow");
        value = value * 10 + digit;
    }
    return value;
}

int validate_case_name(const std::string& name, const std::string& where) {
    expect(!name.empty(), where + ": empty case");
    for (const char character : name) {
        const bool valid = (character >= 'a' && character <= 'z') ||
                           (character >= 'A' && character <= 'Z') ||
                           (character >= '0' && character <= '9') ||
                           character == '_' || character == '.' || character == '-';
        expect(valid, where + ": invalid case character");
    }
    return 0;
}

unsigned hex_nibble(char character, const std::string& where) {
    if (character >= '0' && character <= '9') return static_cast<unsigned>(character - '0');
    if (character >= 'a' && character <= 'f') return static_cast<unsigned>(character - 'a' + 10);
    fail(where + ": hex must be lowercase [0-9a-f]");
}

Matrix parse_memory(const std::string& text, int width, int height,
                    const std::string& where) {
    const std::size_t words = kGuardWords * 2 +
                              static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    expect(text.size() == words * 8, where + ": hex length does not match guarded dimensions");
    Matrix memory(words);
    for (std::size_t word = 0; word < words; ++word) {
        std::uint32_t bits = 0;
        for (unsigned byte = 0; byte < 4; ++byte) {
            const std::size_t at = word * 8 + static_cast<std::size_t>(byte) * 2;
            const unsigned high = hex_nibble(text[at], where);
            const unsigned low = hex_nibble(text[at + 1], where);
            bits |= static_cast<std::uint32_t>(low | (high << 4)) << (byte * 8);
        }
        memory[word] = from_bits(bits);
    }
    for (std::size_t i = 0; i < kGuardWords; ++i) {
        expect(memory[i] == kSentinel, where + ": leading sentinel changed");
        expect(memory[memory.size() - kGuardWords + i] == kSentinel,
               where + ": trailing sentinel changed");
    }
    return memory;
}

Matrix apply_snapshot_once(const Matrix& memory, int width, int height) {
    Matrix output = memory;
    for (int row = 1; row <= height - 2; ++row) {
        for (int column = 1; column <= width - 2; ++column) {
            const std::size_t index = kGuardWords +
                                      static_cast<std::size_t>(row) * static_cast<std::size_t>(width) +
                                      static_cast<std::size_t>(column);
            if (memory[index] != 0 &&
                (memory[index - static_cast<std::size_t>(width)] == 0 ||
                 memory[index + static_cast<std::size_t>(width)] == 0 ||
                 memory[index - 1] == 0 || memory[index + 1] == 0)) {
                output[index] = 0;
            }
        }
    }
    return output;
}

std::uint64_t count_differences(const Matrix& before, const Matrix& after) {
    expect(before.size() == after.size(), "changed-cell comparison length mismatch");
    std::uint64_t changed = 0;
    for (std::size_t i = 0; i < before.size(); ++i) {
        if (before[i] != after[i]) ++changed;
    }
    return changed;
}

std::vector<std::string> expected_header() {
    return {
        "# vibra-native-nonzero-erosion-frozen-v1",
        std::string("# baseline_sha256=") + kBaselineSha256,
        "# rva=0x3869A0",
        "# guard_words=64",
        "# sentinel_i32=0xA5A55A5A",
        "# layout=guarded-row-major-i32-little-endian-hex",
        "# replay=original-snapshot-before-write; pass=1-first-call; pass=2-second-call-on-pass-1-output",
        "record\tcase\twidth\theight\tpass\tinput_le_hex\toutput_le_hex"};
}

bool starts_with(const std::string& text, const char* prefix) {
    return text.rfind(prefix, 0) == 0;
}

struct VectorSummary {
    std::uint64_t records = 0;
    std::uint64_t cases = 0;
    std::uint64_t first_calls = 0;
    std::uint64_t second_calls = 0;
    std::uint64_t elements = 0;
    std::uint64_t changed = 0;
    std::uint64_t first_changed = 0;
    std::uint64_t second_changed = 0;
    std::uint64_t second_positive = 0;
    std::uint64_t category_rows[3] = {0, 0, 0};
    std::uint64_t category_first[3] = {0, 0, 0};
    int max_width = 0;
    int max_height = 0;
};

VectorSummary validate_vectors(const std::string& testdata_dir) {
    const std::string path = testdata_dir + "/" + kFrozenName;
    const std::vector<std::string> lines = read_lines(path);
    const std::vector<std::string> header = expected_header();
    expect(lines.size() > header.size(), "frozen file contains header but no records");
    for (std::size_t i = 0; i < header.size(); ++i) {
        expect(lines[i] == header[i], "frozen header mismatch at line " + std::to_string(i + 1));
    }

    VectorSummary stats;
    std::unordered_set<std::string> pass1_cases;
    std::unordered_set<std::string> pass2_seen;
    Matrix last_output;
    std::string last_case;
    int last_pass = 0;
    int last_width = 0;
    int last_height = 0;
    Matrix center_pass1_output;
    Matrix center_pass2_output;
    bool saw_center_pass1 = false;
    bool saw_center_pass2 = false;

    for (std::size_t line_index = header.size(); line_index < lines.size(); ++line_index) {
        const std::string where = "frozen line " + std::to_string(line_index + 1);
        const std::vector<std::string> fields = split_tabs(lines[line_index]);
        expect(fields.size() == 7, where + ": expected 7 tab-separated fields");
        const std::uint64_t record = parse_unsigned(fields[0], where + " record");
        expect(record == stats.records + 1, where + ": nonconsecutive record number");
        const std::string& name = fields[1];
        validate_case_name(name, where);
        const std::uint64_t width64 = parse_unsigned(fields[2], where + " width");
        const std::uint64_t height64 = parse_unsigned(fields[3], where + " height");
        expect(width64 <= static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max()) &&
               height64 <= static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max()),
               where + ": dimension exceeds int32");
        const int width = static_cast<int>(width64);
        const int height = static_cast<int>(height64);
        const std::uint64_t count = width64 * height64;
        expect(count <= static_cast<std::uint64_t>(std::numeric_limits<std::int32_t>::max()),
               where + ": element count exceeds INT32_MAX");
        const std::uint64_t pass = parse_unsigned(fields[4], where + " pass");
        expect(pass == 1 || pass == 2, where + ": pass must be 1 or 2");

        Matrix before = parse_memory(fields[5], width, height, where + " input");
        Matrix after = parse_memory(fields[6], width, height, where + " output");
        const Matrix rebuilt = apply_snapshot_once(before, width, height);
        expect(after == rebuilt, where + ": native output disagrees with independent snapshot replay");

        Matrix portable_memory = before;
        const bool accepted = vibra::portable::erase_nonzero_with_zero_neighbor_i32(
            portable_memory.data() + kGuardWords, width, height);
        expect(accepted, where + ": portable unexpectedly rejected a frozen input");
        expect(portable_memory == after, where + ": portable output differs from native observation");
        expect(portable_memory == rebuilt, where + ": portable output differs from snapshot replay");

        const std::uint64_t changed = count_differences(before, after);
        if (pass == 1) {
            expect(pass1_cases.insert(name).second, where + ": duplicate pass 1 case " + name);
            ++stats.cases;
            ++stats.first_calls;
            stats.first_changed += changed;
        } else {
            expect(pass1_cases.count(name) == 1, where + ": pass 2 without pass 1 for " + name);
            expect(last_pass == 1 && last_case == name && last_width == width && last_height == height,
                   where + ": pass 2 not immediately paired with matching pass 1 for " + name);
            expect(pass2_seen.insert(name).second, where + ": duplicate pass 2 for " + name);
            expect(before == last_output, where + ": pass 2 input differs from pass 1 output");
            ++stats.second_calls;
            stats.second_changed += changed;
            if (changed != 0) ++stats.second_positive;
        }
        ++stats.records;
        stats.elements += count;
        stats.changed += changed;
        if (width > stats.max_width) stats.max_width = width;
        if (height > stats.max_height) stats.max_height = height;

        int category = -1;
        if (starts_with(name, "dir_")) category = 0;
        if (starts_with(name, "bin_")) category = 1;
        if (starts_with(name, "multi_")) category = 2;
        expect(category >= 0, where + ": unrecognized observation category");
        ++stats.category_rows[category];
        if (pass == 1) ++stats.category_first[category];

        if (name == "dir_center_seed_5x5") {
            if (pass == 1) {
                center_pass1_output = after;
                saw_center_pass1 = true;
            } else {
                center_pass2_output = after;
                saw_center_pass2 = true;
            }
        }
        last_output = std::move(after);
        last_case = name;
        last_pass = static_cast<int>(pass);
        last_width = width;
        last_height = height;
    }

    // Hand-derived 5x5 example: original center is zero, all other data are 7.
    // Pass 1 clears its four cardinal neighbors; pass 2 clears the four interior
    // diagonal corners, producing a 3x3 zero block. Twelve border cells stay 7.
    expect(saw_center_pass1 && saw_center_pass2, "missing hand-check non-idempotence records");
    expect(center_pass1_output.size() == kGuardWords * 2 + 25 &&
           center_pass2_output.size() == kGuardWords * 2 + 25, "center example size mismatch");
    Matrix expected_first(25, 7);
    expected_first[12] = 0;
    for (std::size_t index : {std::size_t{7}, std::size_t{11}, std::size_t{13}, std::size_t{17}}) {
        expected_first[index] = 0;
    }
    Matrix expected_second = expected_first;
    for (std::size_t index : {std::size_t{6}, std::size_t{8}, std::size_t{16}, std::size_t{18}}) {
        expected_second[index] = 0;
    }
    for (std::size_t index = 0; index < 25; ++index) {
        const std::size_t guarded_index = kGuardWords + index;
        expect(center_pass1_output[guarded_index] == expected_first[index],
               "hand-check first pass mismatch at data index " + std::to_string(index));
        expect(center_pass2_output[guarded_index] == expected_second[index],
               "hand-check second pass mismatch at data index " + std::to_string(index));
    }
    expect(count_differences(expected_first, expected_second) == 4,
           "hand-check second pass must clear four cells");

    // Exact census of this frozen ledger; guards against silent truncation.
    expect(stats.records == 1236 && stats.cases == 1162 &&
           stats.first_calls == 1162 && stats.second_calls == 74,
           "unexpected frozen row/call census");
    expect(stats.elements == 408754 && stats.changed == 161129 &&
           stats.first_changed == 154489 && stats.second_changed == 6640 &&
           stats.second_positive == 38, "unexpected frozen value census");
    expect(stats.category_first[0] == 26 && stats.category_first[1] == 989 &&
           stats.category_first[2] == 147, "unexpected first-call category census");
    expect(stats.category_rows[0] == 31 && stats.category_rows[1] == 999 &&
           stats.category_rows[2] == 206, "unexpected row category census");
    expect(stats.max_width == 640 && stats.max_height == 480, "missing 640x480 native frame");
    return stats;
}

struct ContractSummary {
    std::uint64_t checks = 0;
    std::uint64_t forced_allocation_failures = 0;
};

ContractSummary validate_contracts() {
    using vibra::portable::erase_nonzero_with_zero_neighbor_i32;
    constexpr std::int32_t kMax = std::numeric_limits<std::int32_t>::max();
    constexpr std::int32_t kMin = std::numeric_limits<std::int32_t>::min();
    ContractSummary stats;
    const auto check = [&](bool condition, const char* message) {
        ++stats.checks;
        expect(condition, std::string("contract: ") + message);
    };

    Matrix varied(25);
    for (std::size_t i = 0; i < varied.size(); ++i) {
        varied[i] = from_bits(static_cast<std::uint32_t>(0x80000001u +
                           static_cast<std::uint32_t>(i) * 0x1020304u));
    }
    varied[12] = 0;

    // Negative dimensions reject before casts, allocation or writes.
    for (const auto& args : std::vector<std::pair<std::int32_t, std::int32_t>>{
             {-1, 5}, {-2147483647 - 1, 4}, {5, -1}, {5, kMin}, {-1, -1}}) {
        Matrix data = varied;
        check(!erase_nonzero_with_zero_neighbor_i32(data.data(), args.first, args.second),
              "negative dimension was accepted");
        check(data == varied, "negative-dimension call changed data");
    }

    // Positive int32 dimensions whose product exceeds INT32_MAX.
    for (const auto& args : std::vector<std::pair<std::int32_t, std::int32_t>>{
             {kMax, 2}, {65536, 32768}, {32768, 65536}, {46341, 46341}, {kMax, kMax}}) {
        Matrix data = varied;
        check(!erase_nonzero_with_zero_neighbor_i32(data.data(), args.first, args.second),
              "overflowing element count was accepted");
        check(data == varied, "overflow-dimension call changed data");
    }

    // Positive element counts require a non-null row-major input.
    for (const auto& args : std::vector<std::pair<std::int32_t, std::int32_t>>{
             {3, 3}, {1, 1}, {2, 3}, {640, 480}}) {
        check(!erase_nonzero_with_zero_neighbor_i32(nullptr, args.first, args.second),
              "positive-size null array was accepted");
    }

    // A zero element count accepts null, including with one large zero dimension.
    for (const auto& args : std::vector<std::pair<std::int32_t, std::int32_t>>{
             {0, 0}, {0, 1}, {1, 0}, {0, 100}, {100, 0}, {0, kMax}, {kMax, 0}}) {
        check(erase_nonzero_with_zero_neighbor_i32(nullptr, args.first, args.second),
              "zero-size null array was rejected");
    }

    // Non-null zero-sized arrays and both thin dimensions succeed without writes.
    for (const auto& args : std::vector<std::pair<std::int32_t, std::int32_t>>{
             {0, 0}, {0, 5}, {5, 0}, {1, 1}, {2, 2}, {2, 20}, {20, 2}}) {
        Matrix data = varied;
        check(erase_nonzero_with_zero_neighbor_i32(data.data(), args.first, args.second),
              "zero-size/thin valid-shape call failed");
        check(data == varied, "zero-size/thin call changed data");
    }
    std::int32_t edge = from_bits(0x13579BDFu);
    const std::int32_t edge_before = edge;
    check(erase_nonzero_with_zero_neighbor_i32(&edge, kMax, 1),
          "max-width height-one call should short-circuit successfully");
    check(erase_nonzero_with_zero_neighbor_i32(&edge, 1, kMax),
          "width-one max-height call should short-circuit successfully");
    check(edge == edge_before, "height-one/width-one calls wrote dummy memory");

    // Thin/zero calls must not even ask for the private snapshot.
    for (const auto& args : std::vector<std::pair<std::int32_t, std::int32_t>>{
             {0, 0}, {1, 20}, {20, 2}, {kMax, 1}}) {
        Matrix data = varied;
        FailNothrow failure;
        const bool result = erase_nonzero_with_zero_neighbor_i32(data.data(), args.first, args.second);
        check(result, "thin/zero short-circuit failed with unavailable nothrow allocation");
        check(failure.requests() == 0, "thin/zero call unexpectedly requested an allocation");
        check(data == varied || args.first == kMax, "thin call changed data");
    }

    // Force operator new(std::nothrow)/new[] to return null at the ABI boundary.
    for (const auto& shape : std::vector<std::pair<std::int32_t, std::int32_t>>{{3, 3}, {7, 5}, {64, 4}}) {
        const std::size_t count = static_cast<std::size_t>(shape.first) *
                                  static_cast<std::size_t>(shape.second);
        Matrix data(count);
        for (std::size_t i = 0; i < count; ++i) {
            data[i] = from_bits(static_cast<std::uint32_t>(0x80000001u +
                               static_cast<std::uint32_t>(i) * 0x1020304u));
        }
        const std::size_t seed = static_cast<std::size_t>(shape.second / 2) *
                                 static_cast<std::size_t>(shape.first) +
                                 static_cast<std::size_t>(shape.first / 2);
        data[seed] = 0;  // would clear neighbors if a snapshot were available
        const Matrix before = data;
        FailNothrow failure;
        const bool result = erase_nonzero_with_zero_neighbor_i32(data.data(), shape.first, shape.second);
        check(!result, "forced snapshot allocation failure was not reported as false");
        check(failure.requests() == 1, "allocation-failure test did not intercept exactly one request");
        check(data == before, "forced allocation failure changed data");
        ++stats.forced_allocation_failures;
    }
    return stats;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: validate_upstream_nonzero_erosion.exe TESTDATA_DIRECTORY\n");
        return 64;
    }
    try {
        const VectorSummary vectors = validate_vectors(argv[1]);
        const ContractSummary contracts = validate_contracts();
        std::printf("NATIVE_UPSTREAM_NONZERO_EROSION PASS records=%llu cases=%llu first=%llu second=%llu secondPositive=%llu elements=%llu changed=%llu firstChanged=%llu secondChanged=%llu max=%dx%d\n",
                    static_cast<unsigned long long>(vectors.records),
                    static_cast<unsigned long long>(vectors.cases),
                    static_cast<unsigned long long>(vectors.first_calls),
                    static_cast<unsigned long long>(vectors.second_calls),
                    static_cast<unsigned long long>(vectors.second_positive),
                    static_cast<unsigned long long>(vectors.elements),
                    static_cast<unsigned long long>(vectors.changed),
                    static_cast<unsigned long long>(vectors.first_changed),
                    static_cast<unsigned long long>(vectors.second_changed),
                    vectors.max_width, vectors.max_height);
        std::printf("COVERAGE directed=%llu binary=%llu multivalue=%llu sentinelWordsPerSide=64 manualNonIdempotentCenter5x5=PASS firstCleared=4 secondCleared=4\n",
                    static_cast<unsigned long long>(vectors.category_first[0]),
                    static_cast<unsigned long long>(vectors.category_first[1]),
                    static_cast<unsigned long long>(vectors.category_first[2]));
        std::printf("CONTRACT checks=%llu forcedNothrowFailures=%llu result=PASS\n",
                    static_cast<unsigned long long>(contracts.checks),
                    static_cast<unsigned long long>(contracts.forced_allocation_failures));
        return g_fail_nothrow_allocations ? 3 : 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "VALIDATION_FAILED: %s\n", error.what());
        return 1;
    }
}
