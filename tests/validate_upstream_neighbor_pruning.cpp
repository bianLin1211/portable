// Formal staged validator for the portable U32 neighbor-pruning value leaf.
// Loads NO upstream DLL and uses no Win32 API. The only external input is the
// frozen raw-bit TSV produced by the direct native capture and stdlib-only
// extractor. Build together with stage/src/neighbor_pruning.cpp as C++17.
#include "vibra/neighbor_pruning.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <new>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using vibra::neighbor_pruning::retain_horizontal_segment_endpoints_u32;

using ExpectedFn = bool (*)(std::uint32_t*, std::int32_t, std::int32_t) noexcept;
static_assert(std::is_same<decltype(&retain_horizontal_segment_endpoints_u32), ExpectedFn>::value,
              "portable API signature/noexcept mismatch");
static_assert(noexcept(retain_horizontal_segment_endpoints_u32(nullptr, 1, 1)),
              "portable API must be noexcept");

// Standard C++17 replaceable global allocation function, used ONLY as a
// validator-local deterministic bad_alloc injector. No hook exists in the
// portable library itself.
bool g_fail_next_allocation = false;

[[noreturn]] void throw_bad_alloc() {
    throw std::bad_alloc();
}

} // namespace

void* operator new(std::size_t size) {
    if (g_fail_next_allocation) {
        g_fail_next_allocation = false;
        throw_bad_alloc();
    }
    void* p = std::malloc(size == 0u ? 1u : size);
    if (p == nullptr) throw_bad_alloc();
    return p;
}

void* operator new[](std::size_t size) {
    return ::operator new(size);
}

void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {

constexpr std::size_t kExpectedRows = 209u;
constexpr std::size_t kExpectedCells = 23885u;
constexpr std::size_t kGuard = 32u;
constexpr const char* kBaselineDllSha =
    "5b58bde149b27d0d48acae17304d8cd98d67d09cbea929e8b81b6635c3de977f";
constexpr const char* kRawCaptureSha =
    "829f4d9c63191330396644121ee9d70c6c77791af957c9cf22a3647b9e701167";
constexpr const char* kExpectedHeader =
    "id\tmode\twidth\theight\tobject_group\tobject_call_index\tinput_u32_hex\tnative_output_u32_hex";
constexpr const char* kExpectedSemantic =
    "in-place uint32 bits; keep iff v!=0 && ((R&&!L)||(!R&&(L||U||D))); OOB neighbors false; snapshot only";
constexpr const char* kExpectedGroups = "1:8,2:25,3:16,4:160";

struct CheckFailed : std::runtime_error {
    explicit CheckFailed(const std::string& message) : std::runtime_error(message) {}
};

[[noreturn]] void fail(const std::string& message) {
    throw CheckFailed(message);
}

void require(bool condition, const std::string& message) {
    if (!condition) fail(message);
}

bool eq(std::string_view a, std::string_view b) noexcept {
    return a.size() == b.size() && a.find_first_not_of(b) == std::string_view::npos;
}

struct Row {
    std::string id;
    std::string mode;
    std::int32_t width = 0;
    std::int32_t height = 0;
    std::uint32_t group = 0;
    std::uint32_t callIndex = 0;
    std::vector<std::uint32_t> input;
    std::vector<std::uint32_t> nativeOutput;
};

struct Frozen {
    std::vector<Row> rows;
    std::size_t cells = 0;
    std::string rawSha256;
};

bool parse_canonical_uint(std::string_view s, std::uint64_t maxValue, bool allowZero,
                          std::uint64_t& valueOut) {
    if (s.empty()) return false;
    if (s.size() > 1u && s[0] == '0') return false;
    if (!allowZero && s.size() == 1u && s[0] == '0') return false;
    std::uint64_t value = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        const std::uint64_t digit = static_cast<std::uint64_t>(c - '0');
        if (value > (maxValue - digit) / 10u) return false;
        value = value * 10u + digit;
    }
    valueOut = value;
    return true;
}

bool valid_identifier(std::string_view s) {
    if (s.empty() || s[0] < 'a' || s[0] > 'z') return false;
    for (char c : s) {
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
    }
    return true;
}

std::vector<std::string_view> split_tabs(std::string_view line) {
    std::vector<std::string_view> fields;
    std::size_t pos = 0;
    for (;;) {
        const std::size_t tab = line.find('\t', pos);
        if (tab == std::string_view::npos) {
            fields.push_back(line.substr(pos));
            break;
        }
        fields.push_back(line.substr(pos, tab - pos));
        pos = tab + 1u;
    }
    return fields;
}

int hex_nibble(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1; // uppercase A-F is deliberately invalid too
}

std::vector<std::uint32_t> decode_u32_hex(std::string_view hex, std::size_t count, const std::string& where) {
    require(hex.size() == count * 8u, where + ": hex length is not exactly 8*n");
    std::vector<std::uint32_t> values(count, 0u);
    for (std::size_t i = 0; i < count; ++i) {
        std::uint32_t value = 0u;
        for (std::size_t k = 0; k < 8u; ++k) {
            const int nibble = hex_nibble(hex[i * 8u + k]);
            require(nibble >= 0, where + ": non-lowercase-hex digit");
            value = (value << 4u) | static_cast<std::uint32_t>(nibble);
        }
        values[i] = value;
    }
    return values;
}

void parse_frozen_or_throw(const std::string& data, Frozen& frozenOut) {
    require(!data.empty(), "frozen file is empty");
    require(data.back() == '\n', "frozen file is missing final LF");
    require(data.size() <= 16u * 1024u * 1024u, "frozen file exceeds validator size guard");
    for (char raw : data) {
        const unsigned char c = static_cast<unsigned char>(raw);
        require(c == '\n' || c == '\t' || (c >= 0x20u && c <= 0x7eu),
                "frozen file is not canonical printable ASCII/LF/TAB");
    }

    std::vector<std::string_view> lines;
    {
        const std::string_view all(data);
        std::size_t start = 0;
        while (start < all.size()) {
            const std::size_t nl = all.find('\n', start);
            require(nl != std::string_view::npos, "frozen line missing terminating LF");
            lines.push_back(all.substr(start, nl - start));
            start = nl + 1u;
        }
    }
    require(!lines.empty(), "frozen file has no lines");

    static const char* const expectedKeys[] = {
        "format", "version", "upstream_dll_name", "upstream_dll_size", "upstream_dll_sha256",
        "upstream_runtime_rva", "upstream_preferred_imagebase_va", "semantic", "u32_hex",
        "case_order", "case_count", "cell_count", "groups", "independent_replay",
        "raw_capture_sha256"
    };
    std::map<std::string_view, std::string_view> meta;
    std::vector<std::string_view> order;
    std::size_t at = 0;
    while (at < lines.size() && !lines[at].empty() && lines[at][0] == '#') {
        const std::string_view line = lines[at];
        const std::size_t equals = line.find('=');
        require(equals != std::string_view::npos && equals > 1u, "malformed metadata line");
        const std::string_view key = line.substr(1u, equals - 1u);
        const std::string_view value = line.substr(equals + 1u);
        require(meta.emplace(key, value).second, "duplicate metadata key");
        order.push_back(key);
        ++at;
    }
    require(order.size() == sizeof(expectedKeys) / sizeof(expectedKeys[0]),
            "frozen metadata key count mismatch");
    for (std::size_t i = 0; i < order.size(); ++i) {
        require(eq(order[i], expectedKeys[i]), "frozen metadata key/order mismatch");
    }
    const auto value_of = [&](std::string_view key) -> std::string_view {
        const auto it = meta.find(key);
        require(it != meta.end(), "frozen metadata key missing");
        return it->second;
    };
    require(eq(value_of("format"), "vibra.neighbor-pruning-native-vectors"), "frozen format mismatch");
    require(eq(value_of("version"), "1"), "frozen version mismatch");
    require(eq(value_of("upstream_dll_name"), "ViEngine.dll"), "upstream DLL name mismatch");
    require(eq(value_of("upstream_dll_size"), "5109760"), "upstream DLL size mismatch");
    require(eq(value_of("upstream_dll_sha256"), kBaselineDllSha), "upstream DLL SHA-256 mismatch");
    require(eq(value_of("upstream_runtime_rva"), "0x386630"), "runtime RVA metadata mismatch");
    require(eq(value_of("upstream_preferred_imagebase_va"), "0x180386630"), "preferred VA metadata mismatch");
    require(eq(value_of("semantic"), kExpectedSemantic), "semantic metadata mismatch");
    require(eq(value_of("u32_hex"), "8-lowercase-hex-digits-msb-first-per-element-concatenated"),
            "u32 hex encoding metadata mismatch");
    require(eq(value_of("case_order"), "object_group,object_call_index"), "case order metadata mismatch");
    std::uint64_t caseCount = 0;
    std::uint64_t cellCount = 0;
    require(parse_canonical_uint(value_of("case_count"), 1000000u, false, caseCount),
            "case_count is not canonical decimal");
    require(caseCount == kExpectedRows, "case_count does not match frozen baseline");
    require(parse_canonical_uint(value_of("cell_count"), 1000000000u, false, cellCount),
            "cell_count is not canonical decimal");
    require(cellCount == kExpectedCells, "cell_count does not match frozen baseline");
    require(eq(value_of("groups"), kExpectedGroups), "group counts metadata mismatch");
    require(eq(value_of("independent_replay"), "pass"), "independent replay metadata not pass");
    const std::string_view rawSha = value_of("raw_capture_sha256");
    require(rawSha.size() == 64u && rawSha.find_first_not_of("0123456789abcdef") == std::string_view::npos,
            "raw capture digest is not 64 lowercase hex digits");
    require(eq(rawSha, kRawCaptureSha), "raw capture SHA-256 does not match freeze provenance");

    require(at < lines.size() && eq(lines[at], kExpectedHeader), "frozen TSV column header mismatch");
    ++at;
    require(lines.size() - at == kExpectedRows, "frozen row count differs from expected 209");

    Frozen parsed;
    parsed.rawSha256 = std::string(rawSha);
    parsed.rows.reserve(kExpectedRows);
    std::set<std::string> ids;
    std::map<std::string, std::size_t> modeCounts;
    std::uint32_t nextCall[5] = {0u, 0u, 0u, 0u, 0u};
    std::uint32_t previousGroup = 0u;
    std::size_t totalCells = 0;

    for (std::size_t rowIndex = 0; rowIndex < kExpectedRows; ++rowIndex, ++at) {
        const std::string where = "row " + std::to_string(rowIndex);
        const std::vector<std::string_view> fields = split_tabs(lines[at]);
        require(fields.size() == 8u, where + ": expected exactly 8 tab-separated fields");
        require(valid_identifier(fields[0]), where + ": invalid case id");
        require(valid_identifier(fields[1]), where + ": invalid mode");
        Row row;
        row.id = std::string(fields[0]);
        row.mode = std::string(fields[1]);
        require(ids.insert(row.id).second, where + ": duplicate case id " + row.id);

        std::uint64_t widthValue = 0;
        std::uint64_t heightValue = 0;
        std::uint64_t groupValue = 0;
        std::uint64_t callValue = 0;
        require(parse_canonical_uint(fields[2], 2147483647u, false, widthValue), where + ": width is not canonical positive INT32");
        require(parse_canonical_uint(fields[3], 2147483647u, false, heightValue), where + ": height is not canonical positive INT32");
        require(parse_canonical_uint(fields[4], 4u, false, groupValue), where + ": object_group is not 1..4");
        require(parse_canonical_uint(fields[5], 4294967295u, true, callValue), where + ": object_call_index is not canonical uint32");
        row.width = static_cast<std::int32_t>(widthValue);
        row.height = static_cast<std::int32_t>(heightValue);
        row.group = static_cast<std::uint32_t>(groupValue);
        row.callIndex = static_cast<std::uint32_t>(callValue);
        const std::uint64_t n64 = widthValue * heightValue;
        require(n64 > 0u && n64 <= 2147483647u, where + ": width*height outside supported domain");
        require(row.group >= previousGroup, where + ": object groups are not contiguous in order");
        previousGroup = row.group;
        require(row.callIndex == nextCall[row.group], where + ": object_call_index is not sequential for its object_group");
        ++nextCall[row.group];

        const bool modeAllowedForGroup =
            (row.group == 1u && row.mode == "seed_hand") ||
            (row.group == 2u && (row.mode == "solid" || row.mode == "bit_pattern" || row.mode == "degenerate")) ||
            (row.group == 3u && row.mode == "object_reuse") ||
            (row.group == 4u && row.mode == "random_boundary");
        require(modeAllowedForGroup, where + ": mode does not belong to object_group");
        ++modeCounts[row.mode];
        ++modeCounts["group:" + std::to_string(row.group)];

        const std::size_t n = static_cast<std::size_t>(n64);
        row.input = decode_u32_hex(fields[6], n, where + " input");
        row.nativeOutput = decode_u32_hex(fields[7], n, where + " native output");
        totalCells += n;
        parsed.rows.push_back(std::move(row));
    }
    require(totalCells == kExpectedCells, "decoded element count differs from frozen baseline");

    const std::map<std::string, std::size_t> expectedModes = {
        {"seed_hand", 8u}, {"solid", 6u}, {"bit_pattern", 7u}, {"degenerate", 12u},
        {"object_reuse", 16u}, {"random_boundary", 160u},
        {"group:1", 8u}, {"group:2", 25u}, {"group:3", 16u}, {"group:4", 160u}
    };
    require(modeCounts == expectedModes, "mode/group coverage counts differ from frozen baseline");
    require(nextCall[1] == 8u && nextCall[2] == 25u && nextCall[3] == 16u && nextCall[4] == 160u,
            "per-group sequential call counts mismatch");

    static const char* const requiredIds[] = {
        "seed_1x1_zero", "seed_1x1_one", "seed_1x1_signbit", "seed_3x3_single_center_spike",
        "seed_1x4_vertical_run", "seed_7x1_horizontal_run", "seed_3x3_diagonal_only", "seed_5x5_plus",
        "solid_5x5_1to25", "solid_2x5_all_nonzero", "solid_4x3_all_nonzero",
        "bit_4x4_mixed_specials", "bit_1x5_vertical_specials", "bit_7x1_nan_payload_run",
        "narrow_1x16_all_nonzero", "narrow_16x1_all_nonzero",
        "narrow_1x16_alternating_specials", "narrow_16x1_alternating_specials",
        "narrow_1x16_vertical_runs_of_four", "narrow_16x1_horizontal_runs_of_four",
        "narrow_1x2_zero_then_value", "narrow_2x1_value_then_zero",
        "narrow_1x2_vertical_pair", "narrow_2x1_horizontal_pair",
        "narrow_6x1_run_then_isolated", "narrow_1x6_vertical_run_then_isolated",
        "reuse_01_1x1_signbit", "reuse_07_5x5_solid_const", "reuse_10_5x5_checker",
        "reuse_11_1x256_blocks4", "reuse_12_256x1_blocks4", "reuse_13_64x64_pattern_a",
        "reuse_15_64x64_pattern_b", "reuse_16_32x24_return",
        "random_000_1x1", "random_039_32x16", "random_159_32x16"
    };
    for (const char* required : requiredIds) {
        require(ids.find(required) != ids.end(), std::string("required regression case missing: ") + required);
    }
    parsed.cells = totalCells;
    frozenOut = std::move(parsed);
}

bool parse_frozen(const std::string& data, Frozen& frozenOut, std::string& errorOut) {
    try {
        Frozen parsed;
        parse_frozen_or_throw(data, parsed);
        frozenOut = std::move(parsed);
        errorOut.clear();
        return true;
    } catch (const CheckFailed& exc) {
        frozenOut = Frozen{};
        errorOut = exc.what();
        return false;
    }
}

std::string read_binary_file(const char* path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    require(in.good(), "cannot open frozen vectors file");
    const std::streampos end = in.tellg();
    require(end > 0, "frozen vectors file is empty or unreadable");
    const std::uint64_t size64 = static_cast<std::uint64_t>(end);
    require(size64 <= 16u * 1024u * 1024u, "frozen vectors file exceeds validator size guard");
    const std::size_t size = static_cast<std::size_t>(size64);
    in.seekg(0, std::ios::beg);
    require(in.good(), "seek on frozen vectors file failed");
    std::string content(size, '\0');
    in.read(&content[0], static_cast<std::streamsize>(size));
    require(in.gcount() == static_cast<std::streamsize>(size), "short read on frozen vectors file");
    return content;
}

// Independent snapshot replay, deliberately separate from both the portable
// module and the Python extractor. Every condition reads the untouched input.
std::vector<std::uint32_t> independent_replay(const std::vector<std::uint32_t>& input,
                                              std::int32_t width, std::int32_t height) {
    const std::size_t n = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    require(input.size() == n, "reference replay input length mismatch");
    std::vector<std::uint32_t> output(n, 0u);
    const auto nonzero = [&](int x, int y) -> bool {
        if (x < 0 || y < 0 || x >= width || y >= height) return false;
        return input[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)] != 0u;
    };
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x);
            const std::uint32_t v = input[i];
            if (v == 0u) continue;
            const bool left = nonzero(x - 1, y);
            const bool right = nonzero(x + 1, y);
            const bool up = nonzero(x, y - 1);
            const bool down = nonzero(x, y + 1);
            const bool keep = (right && !left) || (!right && (left || up || down));
            output[i] = keep ? v : 0u;
        }
    }
    return output;
}

struct GuardedResult {
    bool ok = false;
    bool guardsOk = false;
    std::vector<std::uint32_t> output;
};

GuardedResult call_portable_guarded(const std::vector<std::uint32_t>& input,
                                    std::int32_t width, std::int32_t height) {
    const std::size_t n = input.size();
    std::vector<std::uint32_t> buffer(kGuard + n + kGuard, 0u);
    for (std::size_t k = 0; k < kGuard; ++k) {
        buffer[k] = 0xA5A5A5A5u ^ static_cast<std::uint32_t>(k * 0x01010101u);
        buffer[kGuard + n + k] = 0x5A5A5A5Au ^ static_cast<std::uint32_t>(k * 0x01010101u);
    }
    if (n != 0u) std::memcpy(buffer.data() + kGuard, input.data(), n * sizeof(std::uint32_t));
    GuardedResult result;
    result.ok = retain_horizontal_segment_endpoints_u32(buffer.data() + kGuard, width, height);
    result.guardsOk = true;
    for (std::size_t k = 0; k < kGuard; ++k) {
        if (buffer[k] != (0xA5A5A5A5u ^ static_cast<std::uint32_t>(k * 0x01010101u))) result.guardsOk = false;
        if (buffer[kGuard + n + k] != (0x5A5A5A5Au ^ static_cast<std::uint32_t>(k * 0x01010101u))) result.guardsOk = false;
    }
    result.output.assign(buffer.begin() + static_cast<std::ptrdiff_t>(kGuard),
                         buffer.begin() + static_cast<std::ptrdiff_t>(kGuard + n));
    return result;
}

void report_first_cell_mismatch(const char* what, const Row& row, std::size_t index,
                                std::uint32_t got, std::uint32_t want) {
    std::fprintf(stderr, "MISMATCH[%s] id=%s x=%zu y=%zu input=%08X got=%08X want=%08X\n",
                 what, row.id.c_str(), index % static_cast<std::size_t>(row.width),
                 index / static_cast<std::size_t>(row.width), row.input[index], got, want);
}

std::size_t test_parser_negative_mutations(const std::string& validData) {
    std::size_t rejected = 0;
    const auto expect_reject = [&](const char* name, const std::string& mutated) {
        Frozen dummy;
        std::string error;
        if (parse_frozen(mutated, dummy, error)) {
            fail(std::string("strict parser accepted mutated input: ") + name);
        }
        ++rejected;
    };
    {
        std::string m = validData;
        const std::size_t row = m.find("\nbit_3x1_sign_ff_sign\t");
        require(row != std::string::npos, "mutation setup: target row not found");
        std::size_t field = row + 1u;
        for (int i = 0; i < 6; ++i) {
            field = m.find('\t', field);
            require(field != std::string::npos, "mutation setup: target input field not found");
            ++field;
        }
        require(field + 8u < m.size() && m[field + 8u] == 'f', "mutation setup: expected lowercase f");
        m[field + 8u] = 'F';
        expect_reject("uppercase hex digit", m);
    }
    {
        std::string m = validData;
        const std::size_t row = m.find("\nbit_3x1_sign_ff_sign\t");
        require(row != std::string::npos, "mutation setup: target row not found");
        std::size_t field = row + 1u;
        for (int i = 0; i < 6; ++i) {
            field = m.find('\t', field);
            require(field != std::string::npos, "mutation setup: target input field not found");
            ++field;
        }
        m.erase(field, 1u);
        expect_reject("truncated hex field", m);
    }
    {
        std::string m = validData;
        const std::size_t nl = m.find('\n');
        require(nl != std::string::npos, "mutation setup: no LF");
        m.insert(nl, 1u, '\r');
        expect_reject("CRLF line ending", m);
    }
    {
        std::string m = validData;
        m.pop_back();
        expect_reject("missing final LF", m);
    }
    {
        std::string m = validData;
        const std::size_t at = m.find("#version=1\n");
        require(at != std::string::npos, "mutation setup: version metadata not found");
        m.replace(at, 11u, "#version=2\n");
        expect_reject("wrong metadata version", m);
    }
    {
        std::string m = validData;
        const std::size_t at = m.find("#version=1\n");
        require(at != std::string::npos, "mutation setup: version metadata not found");
        m.replace(at, 11u, "#version=1\n#version=1\n");
        expect_reject("duplicate metadata key", m);
    }
    {
        std::string m = validData;
        const std::size_t at = m.find("native_output_u32_hex");
        require(at != std::string::npos, "mutation setup: header column not found");
        m[at + 14u] = 'X';
        expect_reject("wrong TSV header", m);
    }
    {
        std::string m = validData;
        const std::size_t at = m.find("seed_1x1_zero");
        require(at != std::string::npos, "mutation setup: first row not found");
        m[at] = static_cast<char>(0x80);
        expect_reject("non-ASCII byte", m);
    }
    return rejected;
}

std::size_t g_handCases = 0;
std::size_t g_handCells = 0;

void expect_hand(const char* name, std::int32_t width, std::int32_t height,
                 const std::vector<std::uint32_t>& input,
                 const std::vector<std::uint32_t>& expected) {
    require(input.size() == static_cast<std::size_t>(width) * static_cast<std::size_t>(height),
            std::string("hand case input size bug: ") + name);
    require(expected.size() == input.size(), std::string("hand case expected size bug: ") + name);
    const GuardedResult result = call_portable_guarded(input, width, height);
    require(result.ok, std::string("hand case returned false: ") + name);
    require(result.guardsOk, std::string("hand case guard failure: ") + name);
    for (std::size_t i = 0; i < expected.size(); ++i) {
        if (result.output[i] != expected[i]) {
            char detail[256];
            std::snprintf(detail, sizeof(detail), "hand case %s cell %zu got %08X want %08X",
                          name, i, result.output[i], expected[i]);
            fail(detail);
        }
    }
    ++g_handCases;
    g_handCells += input.size();
}

std::size_t test_algebraic_hand_cases() {
    // Full solid 5x5: only the two horizontal boundary columns survive.
    {
        std::vector<std::uint32_t> in(25u), expected(25u, 0u);
        for (std::size_t i = 0; i < in.size(); ++i) in[i] = 0x10000000u + static_cast<std::uint32_t>(i);
        for (std::size_t y = 0; y < 5u; ++y) {
            expected[y * 5u + 0u] = in[y * 5u + 0u];
            expected[y * 5u + 4u] = in[y * 5u + 4u];
        }
        expect_hand("solid_5x5_boundary_columns", 5, 5, in, expected);
    }
    // Width exactly 2: both columns have an edge-adjacent horizontal partner.
    {
        std::vector<std::uint32_t> in(8u);
        for (std::size_t i = 0; i < in.size(); ++i) in[i] = 0x80000000u | static_cast<std::uint32_t>(i + 1u);
        expect_hand("solid_2x4_all_retained", 2, 4, in, in);
    }
    // Width 1 / height 5: every element is coupled to a vertical neighbor.
    {
        const std::vector<std::uint32_t> in = {0xDEADBEEFu, 0x80000000u, 0xFFFFFFFFu, 1u, 2u};
        expect_hand("solid_width1_vertical_chain", 1, 5, in, in);
    }
    // Height 1 / width 5: horizontal chain keeps only both endpoints.
    {
        const std::vector<std::uint32_t> in = {0x00000001u, 0x80000000u, 0x7FC00000u, 0xFFFFFFFFu, 0x00000002u};
        const std::vector<std::uint32_t> expected = {in[0], 0u, 0u, 0u, in[4]};
        expect_hand("solid_height1_horizontal_endpoints", 5, 1, in, expected);
    }
    // Both checkerboard parities: every nonzero is orthogonally isolated.
    {
        std::vector<std::uint32_t> in(25u, 0u), expected(25u, 0u);
        for (int y = 0; y < 5; ++y)
            for (int x = 0; x < 5; ++x)
                if (((x + y) & 1) == 0) in[static_cast<std::size_t>(y * 5 + x)] = 0xA0000000u | static_cast<std::uint32_t>(y * 5 + x + 1);
        expect_hand("checkerboard_even_parity_all_zero", 5, 5, in, expected);
        for (int y = 0; y < 5; ++y)
            for (int x = 0; x < 5; ++x)
                if (((x + y) & 1) != 0) in[static_cast<std::size_t>(y * 5 + x)] = 0xFFFFFFFFu;
                else in[static_cast<std::size_t>(y * 5 + x)] = 0u;
        expect_hand("checkerboard_odd_parity_all_zero", 5, 5, in, expected);
    }
    // 0x80000000 is a nonzero u32 bit word and is copied verbatim at endpoints.
    {
        const std::vector<std::uint32_t> in = {0x80000000u, 0x80000000u, 0x80000000u, 0x80000000u, 0x80000000u};
        const std::vector<std::uint32_t> expected = {0x80000000u, 0u, 0u, 0u, 0x80000000u};
        expect_hand("signbit_solid_row_endpoints", 5, 1, in, expected);
    }
    {
        std::vector<std::uint32_t> in(9u, 0u), expected(9u, 0u);
        in[4] = 0x80000000u;
        expect_hand("signbit_isolated_center_dropped", 3, 3, in, expected);
    }
    {
        std::vector<std::uint32_t> in(6u, 0u); // width 3, height 2
        in[0] = 0x80000000u;
        in[3] = 0x80000000u;
        expect_hand("signbit_vertical_pair_at_left_edge_kept", 3, 2, in, in);
    }
    {
        const std::vector<std::uint32_t> in = {0x80000001u, 0xFFFFFFFFu, 0x00000001u};
        const std::vector<std::uint32_t> expected = {0x80000001u, 0u, 0x00000001u};
        expect_hand("signbit_mixed_raw_bits_endpoints_exact", 3, 1, in, expected);
    }
    // Snapshot, not cascading: a middle element of a horizontal run dies even
    // though the surviving left endpoint remains nonzero during the same call.
    {
        const std::vector<std::uint32_t> in = {0u, 0x11111111u, 0x22222222u, 0x33333333u, 0u};
        const std::vector<std::uint32_t> expected = {0u, 0x11111111u, 0u, 0x33333333u, 0u};
        expect_hand("snapshot_horizontal_run3_no_cascade", 5, 1, in, expected);
        const GuardedResult second = call_portable_guarded(expected, 5, 1);
        require(second.ok && second.guardsOk, "second snapshot pass failed unexpectedly");
        require(second.output == std::vector<std::uint32_t>(5u, 0u),
                "second pass over remaining isolated endpoints should zero the row (non-idempotent)");
        ++g_handCases;
        g_handCells += 5u;
    }
    // Vertical chains keep internal nonzeros; horizontal runs of four keep only
    // their endpoints; zeros and gaps are untouched.
    {
        const std::vector<std::uint32_t> vertical = {9u, 8u, 7u, 6u, 0u, 5u};
        const std::vector<std::uint32_t> expectedVertical = {9u, 8u, 7u, 6u, 0u, 0u};
        expect_hand("vertical_chain4_and_isolated", 1, 6, vertical, expectedVertical);
        const std::vector<std::uint32_t> horizontal = {9u, 8u, 7u, 6u, 0u, 5u};
        const std::vector<std::uint32_t> expectedHorizontal = {9u, 0u, 0u, 6u, 0u, 0u};
        expect_hand("horizontal_run4_and_isolated", 6, 1, horizontal, expectedHorizontal);
    }
    {
        const std::vector<std::uint32_t> in = {0u};
        expect_hand("1x1_zero_stays_zero", 1, 1, in, in);
        const std::vector<std::uint32_t> one = {0xFFFFFFFFu};
        const std::vector<std::uint32_t> zero = {0u};
        expect_hand("1x1_nonzero_is_isolated", 1, 1, one, zero);
    }
    return g_handCases;
}

std::size_t test_invalid_contract() {
    constexpr std::size_t total = 64u;
    constexpr std::size_t offset = 8u;
    std::vector<std::uint32_t> buffer(total, 0u);
    for (std::size_t i = 0; i < total; ++i) buffer[i] = 0x5A100000u | static_cast<std::uint32_t>(i);
    const std::vector<std::uint32_t> snapshot = buffer;
    std::uint32_t* const matrix = buffer.data() + offset;
    std::size_t rejected = 0;
    const auto expect_false_unchanged = [&](const char* name, std::uint32_t* pointer,
                                            std::int32_t width, std::int32_t height) {
        const bool ok = retain_horizontal_segment_endpoints_u32(pointer, width, height);
        if (ok) fail(std::string("invalid contract case returned true: ") + name);
        if (buffer != snapshot) fail(std::string("invalid contract case modified its buffer: ") + name);
        ++rejected;
    };
    expect_false_unchanged("nullptr_positive_dims", nullptr, 5, 5);
    expect_false_unchanged("nullptr_zero_dims", nullptr, 0, 0);
    expect_false_unchanged("width_zero", matrix, 0, 5);
    expect_false_unchanged("height_zero", matrix, 5, 0);
    expect_false_unchanged("both_zero", matrix, 0, 0);
    expect_false_unchanged("width_negative", matrix, -1, 5);
    expect_false_unchanged("height_negative", matrix, 5, -1);
    expect_false_unchanged("both_negative", matrix, -3, -4);
    expect_false_unchanged("int32_min_width", matrix, (-2147483647 - 1), 1);
    expect_false_unchanged("int32_min_height", matrix, 1, (-2147483647 - 1));
    expect_false_unchanged("int32_min_both", matrix, (-2147483647 - 1), (-2147483647 - 1));
    expect_false_unchanged("product_int32max_plus_one_a", matrix, 65536, 32768);
    expect_false_unchanged("product_int32max_plus_one_b", matrix, 2147483647, 2);
    expect_false_unchanged("product_int32max_times_five", matrix, 2147483647, 5);
    expect_false_unchanged("product_large_65535_squared", matrix, 65535, 65535);
    expect_false_unchanged("product_int32max_squared", matrix, 2147483647, 2147483647);
    return rejected;
}

void test_allocation_failure() {
    std::vector<std::uint32_t> input(25u);
    for (std::size_t i = 0; i < input.size(); ++i) input[i] = 0x81000000u | static_cast<std::uint32_t>(i + 1u);
    // Build all storage before arming; the very next global allocation must be
    // the portable module's private snapshot vector.
    std::vector<std::uint32_t> buffer(kGuard + input.size() + kGuard, 0u);
    for (std::size_t k = 0; k < kGuard; ++k) {
        buffer[k] = 0xA5A5A5A5u ^ static_cast<std::uint32_t>(k);
        buffer[kGuard + input.size() + k] = 0x5A5A5A5Au ^ static_cast<std::uint32_t>(k);
    }
    std::memcpy(buffer.data() + kGuard, input.data(), input.size() * sizeof(std::uint32_t));
    const std::vector<std::uint32_t> before = buffer;

    require(!g_fail_next_allocation, "allocation-failure injector was unexpectedly armed");
    g_fail_next_allocation = true;
    const bool ok = retain_horizontal_segment_endpoints_u32(buffer.data() + kGuard, 5, 5);
    const bool injectorConsumed = !g_fail_next_allocation;
    require(!ok, "allocation failure did not return false");
    require(injectorConsumed, "allocation failure was not exercised by the portable snapshot allocation");
    require(buffer == before, "allocation failure modified values or guards");

    // Normal recovery immediately afterwards: failed state must not persist.
    const bool retryOk = retain_horizontal_segment_endpoints_u32(buffer.data() + kGuard, 5, 5);
    require(retryOk, "portable call failed after recovery from injected bad_alloc");
    for (std::size_t y = 0; y < 5u; ++y) {
        for (std::size_t x = 0; x < 5u; ++x) {
            const std::size_t i = y * 5u + x;
            const std::uint32_t expected = (x == 0u || x == 4u) ? input[i] : 0u;
            require(buffer[kGuard + i] == expected, "post-failure recovery output mismatch");
        }
    }
    for (std::size_t k = 0; k < kGuard; ++k) {
        require(buffer[k] == before[k], "before-guard changed after recovery call");
        require(buffer[kGuard + input.size() + k] == before[kGuard + input.size() + k],
                "after-guard changed after recovery call");
    }
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 2) {
            std::fprintf(stderr, "usage: validate_upstream_neighbor_pruning <frozen_vectors.tsv>\n");
            return 2;
        }
        std::string frozen_path = argv[1];
        std::error_code ec;
        if (std::filesystem::is_directory(frozen_path, ec)) {
            frozen_path += "/native_upstream_neighbor_pruning_vectors.tsv";
        }
        const std::string data = read_binary_file(frozen_path.c_str());
        Frozen frozen;
        std::string parseError;
        require(parse_frozen(data, frozen, parseError),
                "strict frozen parse failed: " + parseError);
        std::printf("PASS upstream_neighbor_pruning parser: rows=%zu cells=%zu raw_sha256=%s\n",
                    frozen.rows.size(), frozen.cells, kRawCaptureSha);
        const std::size_t parserNegativeCount = test_parser_negative_mutations(data);
        std::printf("PASS upstream_neighbor_pruning parser_negative: rejected=%zu/%zu\n",
                    parserNegativeCount, parserNegativeCount);

        std::size_t nativeMismatches = 0;
        std::size_t portableMismatches = 0;
        std::size_t guardFailures = 0;
        std::size_t falseReturns = 0;
        std::size_t comparedCells = 0;
        std::size_t reportedNative = 0;
        std::size_t reportedPortable = 0;
        for (const Row& row : frozen.rows) {
            const std::vector<std::uint32_t> reference = independent_replay(row.input, row.width, row.height);
            const GuardedResult result = call_portable_guarded(row.input, row.width, row.height);
            if (!result.ok) ++falseReturns;
            if (!result.guardsOk) ++guardFailures;
            require(result.output.size() == row.input.size(), "portable result size mismatch for " + row.id);
            const std::size_t n = row.input.size();
            for (std::size_t i = 0; i < n; ++i) {
                ++comparedCells;
                if (reference[i] != row.nativeOutput[i]) {
                    ++nativeMismatches;
                    if (reportedNative < 8u) {
                        report_first_cell_mismatch("native-vs-replay", row, i, row.nativeOutput[i], reference[i]);
                        ++reportedNative;
                    }
                }
                if (result.output[i] != row.nativeOutput[i] || result.output[i] != reference[i]) {
                    ++portableMismatches;
                    if (reportedPortable < 8u) {
                        report_first_cell_mismatch("portable-vs-frozen-native", row, i, result.output[i], row.nativeOutput[i]);
                        ++reportedPortable;
                    }
                }
            }
        }
        require(comparedCells == kExpectedCells, "compared element count mismatch");
        require(falseReturns == 0u, "portable returned false for a valid frozen case");
        require(guardFailures == 0u, "portable wrote outside the matrix (guard changed)");
        require(nativeMismatches == 0u, "frozen native output differs from independent snapshot replay");
        require(portableMismatches == 0u, "portable output differs from frozen native/reference");
        std::printf("PASS upstream_neighbor_pruning native_replay: rows=%zu cells=%zu mismatches=%zu\n",
                    frozen.rows.size(), comparedCells, nativeMismatches);
        std::printf("PASS upstream_neighbor_pruning portable_native_replay: rows=%zu cells=%zu mismatches=%zu false_returns=%zu guard_failures=%zu\n",
                    frozen.rows.size(), comparedCells, portableMismatches, falseReturns, guardFailures);

        const std::size_t handCases = test_algebraic_hand_cases();
        std::printf("PASS upstream_neighbor_pruning algebraic_hand: cases=%zu cells=%zu explicit_expected_mismatches=0\n",
                    handCases, g_handCells);

        const std::size_t invalidCases = test_invalid_contract();
        std::printf("PASS upstream_neighbor_pruning invalid_contract: rejected=%zu buffer_or_guard_changes=0\n", invalidCases);

        test_allocation_failure();
        std::printf("PASS upstream_neighbor_pruning allocation_failure: bad_alloc->false, values/guards unchanged=YES, recovery=PASS\n");
        std::printf("PASS upstream_neighbor_pruning api_signature_noexcept\n");
        std::printf("PASS upstream_neighbor_pruning result rows=%zu cells=%zu native_mismatches=0 portable_mismatches=0 guard_failures=0 hand_cases=%zu invalid_cases=%zu parser_negative_cases=%zu bad_alloc_case=PASS\n",
                    frozen.rows.size(), comparedCells, handCases, invalidCases, parserNegativeCount);
        std::printf("PASS upstream_neighbor_pruning all_checks=true\n");
        return 0;
    } catch (const std::exception& exc) {
        std::fprintf(stderr, "RESULT: FAIL reason=%s\n", exc.what());
        return 1;
    } catch (...) {
        std::fprintf(stderr, "RESULT: FAIL reason=unknown non-std exception\n");
        return 1;
    }
}
