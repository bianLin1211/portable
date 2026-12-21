// Pure-standard-library validator for the frozen native evidence, with an
// independent arithmetic replay and fixed checked-API expectations.  On
// Windows every array-backed call is additionally placed between PROT_NONE
// guard pages and the data page is set PAGE_READONLY before the call.

#include "vibra/index_state.hpp"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using vibra::portable::WeightedIndexState;
using vibra::portable::WeightedIndexStateStatus;
using Status = WeightedIndexStateStatus;

constexpr std::int32_t kMinCounter = -128;
constexpr std::int32_t kI32Min = std::numeric_limits<std::int32_t>::min();
constexpr std::int32_t kI32Max = std::numeric_limits<std::int32_t>::max();
constexpr std::uint64_t kMask32 = UINT64_C(0xffffffff);
constexpr std::size_t kExpectedRows = 3351;

[[noreturn]] void Fail(const std::string& message) {
    throw std::runtime_error(message);
}

void Require(bool condition, const std::string& message) {
    if (!condition) {
        Fail(message);
    }
}

std::uint32_t Unsigned(std::int32_t value) noexcept {
    return static_cast<std::uint32_t>(value);
}

std::int64_t SignedFromU32(std::uint32_t bits) noexcept {
    const std::uint64_t wide = bits;
    return (wide & UINT64_C(0x80000000)) != 0
               ? static_cast<std::int64_t>(wide) - INT64_C(0x100000000)
               : static_cast<std::int64_t>(wide);
}

std::int32_t Signed32(std::uint32_t bits) noexcept {
    return static_cast<std::int32_t>(SignedFromU32(bits));
}

#ifdef _WIN32
std::string ErrorCode(unsigned long code) {
    return std::to_string(code);
}
#endif

struct Piece {
    bool trap = false;
    bool zero_sum = false;
    std::int32_t value = 0;
};

// Deliberately different coding style from the module: unsigned 64-bit
// accumulators, explicit 32-bit masks, manual sign extension, and int64_t '/'.
Piece WeightedReplay(const std::int32_t* values, std::size_t length) noexcept {
    std::uint64_t total = 0;
    std::uint64_t weighted_total = 0;
    for (std::size_t i = 0; i < length; ++i) {
        const std::uint64_t raw = Unsigned(values[i]);
        total = (total + raw) & kMask32;
        weighted_total =
            (weighted_total + (static_cast<std::uint64_t>(i) * raw)) & kMask32;
    }
    if (total == 0) {
        return Piece{false, true, static_cast<std::int32_t>(length / 2)};
    }
    const std::int64_t numerator =
        SignedFromU32(static_cast<std::uint32_t>(weighted_total));
    const std::int64_t denominator =
        SignedFromU32(static_cast<std::uint32_t>(total));
    if (numerator == kI32Min && denominator == -1) {
        return Piece{true, false, 0};
    }
    const std::int64_t quotient = numerator / denominator;  // toward zero
    return Piece{false, false, static_cast<std::int32_t>(quotient)};
}

struct ReplayResult {
    Status status = Status::ok;
    std::int32_t value = 0;
    std::int32_t final_counter = 0;
    bool entry_noop = false;
    bool zero_sum_direct = false;
    bool negative_intermediate = false;
    bool fixed_point = false;
    bool exhausted = false;
};

ReplayResult Reject(Status status) {
    ReplayResult result;
    result.status = status;
    return result;
}

ReplayResult Replay(const std::vector<std::int32_t>& values,
                    std::int32_t count, std::int32_t initial,
                    std::int32_t counter, bool pointer_null) {
    ReplayResult result;
    if (counter > 10) {
        result.value = initial;
        result.final_counter = counter;
        result.entry_noop = true;
        return result;
    }
    if (count < 0) {
        return Reject(Status::invalid_count);
    }
    if (count == 0) {
        if (initial > 0) {
            return Reject(Status::invalid_initial);
        }
        if (counter < kMinCounter) {
            return Reject(Status::unsupported_counter);
        }
        result.final_counter = counter;
        return result;
    }
    if (pointer_null) {
        return Reject(Status::null_values);
    }
    if (initial > count) {
        return Reject(Status::invalid_initial);
    }
    if (counter < kMinCounter) {
        return Reject(Status::unsupported_counter);
    }
    Require(values.size() == static_cast<std::size_t>(count),
            "independent replay storage length");

    std::int32_t position = initial;
    std::int32_t state = counter;
    for (int iteration = 0; iteration < 200; ++iteration) {
        if (position < 0) {
            const Piece direct = WeightedReplay(values.data(), values.size());
            if (direct.trap) {
                return Reject(Status::division_overflow);
            }
            position = direct.value;
            if (direct.zero_sum || state < 0) {
                result.value = position;
                result.final_counter = state;
                result.zero_sum_direct = direct.zero_sum;
                return result;
            }
        } else {
            if (position > count) {
                return Reject(Status::unsafe_intermediate_position);
            }
            const std::size_t split = static_cast<std::size_t>(position);
            const Piece left = WeightedReplay(values.data(), split);
            const Piece right =
                WeightedReplay(values.data() + split,
                               values.size() - split);
            if (left.trap || right.trap) {
                return Reject(Status::division_overflow);
            }
            const std::uint32_t raw = static_cast<std::uint32_t>(
                (static_cast<std::uint64_t>(Unsigned(left.value)) +
                 static_cast<std::uint64_t>(Unsigned(right.value)) +
                 static_cast<std::uint64_t>(Unsigned(position)) + 1) &
                kMask32);
            const std::int64_t signed_raw = SignedFromU32(raw);
            const std::int64_t next_wide = signed_raw / 2;  // toward zero
            const std::int32_t next = static_cast<std::int32_t>(next_wide);
            if (next == position) {
                result.value = position;
                result.final_counter = state;
                result.fixed_point = true;
                return result;
            }
            position = next;
            if (position < 0) {
                result.negative_intermediate = true;
            }
        }
        state = Signed32(
            static_cast<std::uint32_t>((static_cast<std::uint64_t>(
                                            Unsigned(state)) +
                                        1) &
                                       kMask32));
        if (state > 10) {
            result.value = position;
            result.final_counter = state;
            result.exhausted = true;
            return result;
        }
    }
    Fail("independent replay exceeded its accepted-domain iteration bound");
}

class GuardedArray {
public:
    explicit GuardedArray(const std::vector<std::int32_t>& source)
        : snapshot_(source) {
        if (source.empty()) {
            return;
        }
#ifdef _WIN32
        SYSTEM_INFO info;
        GetSystemInfo(&info);
        page_size_ = static_cast<std::size_t>(info.dwPageSize);
        Require(page_size_ != 0, "GetSystemInfo returned zero page size");
        data_bytes_ = source.size() * sizeof(std::int32_t);
        data_pages_ =
            ((data_bytes_ + page_size_ - 1) / page_size_) * page_size_;
        allocation_bytes_ = page_size_ + data_pages_ + page_size_;
        base_ = static_cast<std::uint8_t*>(
            VirtualAlloc(nullptr, allocation_bytes_,
                         MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        Require(base_ != nullptr,
                "VirtualAlloc failed: " + ErrorCode(GetLastError()));
        data_ = base_ + page_size_;
        std::memcpy(data_, snapshot_.data(), data_bytes_);
        DWORD old_protect = 0;
        Require(VirtualProtect(base_, page_size_, PAGE_NOACCESS,
                               &old_protect) != 0,
                "VirtualProtect lower guard failed: " +
                    ErrorCode(GetLastError()));
        Require(VirtualProtect(data_ + data_pages_, page_size_, PAGE_NOACCESS,
                               &old_protect) != 0,
                "VirtualProtect upper guard failed: " +
                    ErrorCode(GetLastError()));
        Require(VirtualProtect(data_, data_pages_, PAGE_READONLY,
                               &old_protect) != 0,
                "VirtualProtect read-only data failed: " +
                    ErrorCode(GetLastError()));
        pointer_ = reinterpret_cast<const std::int32_t*>(data_);
        guarded_ = true;
#else
        fallback_ = source;
        data_ = reinterpret_cast<std::uint8_t*>(fallback_.data());
        pointer_ = fallback_.data();
#endif
    }

    GuardedArray(const GuardedArray&) = delete;
    GuardedArray& operator=(const GuardedArray&) = delete;

    ~GuardedArray() {
#ifdef _WIN32
        if (base_ != nullptr) {
            VirtualFree(base_, 0, MEM_RELEASE);
        }
#endif
    }

    const std::int32_t* pointer() const noexcept { return pointer_; }
    bool guarded() const noexcept { return guarded_; }

    void VerifyUnchanged() const {
        if (snapshot_.empty()) {
            return;
        }
        Require(std::memcmp(data_, snapshot_.data(), data_bytes_) == 0,
                "array bytes changed during call");
    }

private:
    std::vector<std::int32_t> snapshot_;
    std::uint8_t* data_ = nullptr;
    const std::int32_t* pointer_ = nullptr;
    std::size_t data_bytes_ = 0;
    bool guarded_ = false;
#ifdef _WIN32
    std::uint8_t* base_ = nullptr;
    std::size_t page_size_ = 0;
    std::size_t data_pages_ = 0;
    std::size_t allocation_bytes_ = 0;
#else
    std::vector<std::int32_t> fallback_;
#endif
};

void RequireState(const std::string& label, const WeightedIndexState& actual,
                  Status expected_status, std::int32_t expected_value,
                  std::int32_t expected_final_counter) {
    Require(actual.status == expected_status,
            label + ": status mismatch, got " +
                std::to_string(static_cast<std::int32_t>(actual.status)));
    Require(actual.value == expected_value,
            label + ": value mismatch, got " + std::to_string(actual.value) +
                " expected " + std::to_string(expected_value));
    Require(actual.final_counter == expected_final_counter,
            label + ": final counter mismatch, got " +
                std::to_string(actual.final_counter) + " expected " +
                std::to_string(expected_final_counter));
}

struct FixedStats {
    std::size_t checks = 0;
    std::size_t guarded_array_checks = 0;
};

void CheckArray(const std::string& label,
                const std::vector<std::int32_t>& values, std::int32_t count,
                std::int32_t initial, std::int32_t counter,
                Status expected_status, std::int32_t expected_value,
                std::int32_t expected_final, FixedStats& stats) {
    Require(values.empty() ||
                (count > 0 &&
                 static_cast<std::size_t>(count) == values.size()),
            label + ": malformed fixed test storage");
    GuardedArray guarded(values);
    const std::int32_t* pointer = values.empty() ? nullptr : guarded.pointer();
    const WeightedIndexState actual =
        vibra::portable::weighted_index_state_i32(pointer, count, initial,
                                                  counter);
    RequireState(label, actual, expected_status, expected_value,
                 expected_final);
    guarded.VerifyUnchanged();
    const ReplayResult model =
        Replay(values, count, initial, counter, pointer == nullptr);
    RequireState(label + " independent", WeightedIndexState{
                                              model.value,
                                              model.final_counter,
                                              model.status,
                                          },
                 expected_status, expected_value, expected_final);
    ++stats.checks;
    if (!values.empty()) {
        ++stats.guarded_array_checks;
#ifdef _WIN32
        Require(guarded.guarded(), label + ": read-only guard was not active");
#endif
    }
}

void CheckRawPointer(const std::string& label, const std::int32_t* pointer,
                     std::int32_t count, std::int32_t initial,
                     std::int32_t counter, Status expected_status,
                     std::int32_t expected_value,
                     std::int32_t expected_final, FixedStats& stats) {
    const WeightedIndexState actual =
        vibra::portable::weighted_index_state_i32(pointer, count, initial,
                                                  counter);
    RequireState(label, actual, expected_status, expected_value,
                 expected_final);
    const ReplayResult model =
        Replay(std::vector<std::int32_t>(), count, initial, counter,
               pointer == nullptr);
    RequireState(label + " independent",
                 WeightedIndexState{model.value, model.final_counter,
                                    model.status},
                 expected_status, expected_value, expected_final);
    ++stats.checks;
}

void FixedExpectations(FixedStats& stats) {
    const Status ok = Status::ok;
    const Status invalid_count = Status::invalid_count;
    const Status unsupported = Status::unsupported_counter;
    const Status null_values = Status::null_values;
    const Status invalid_initial = Status::invalid_initial;
    const Status unsafe_position = Status::unsafe_intermediate_position;
    const Status division_overflow = Status::division_overflow;

    // Direct weighted wrap-to-zero: the native zero-sum special case returns
    // count/2 immediately (before incrementing the counter) for all c <= 10.
    const std::vector<std::int32_t> zero_sum = {8, 11, -19};
    CheckArray("direct-zero/c=-128", zero_sum, 3, -1, -128, ok, 1, -128,
               stats);
    CheckArray("direct-zero/c=-1", zero_sum, 3, -1, -1, ok, 1, -1, stats);
    CheckArray("direct-zero/c=0", zero_sum, 3, -1, 0, ok, 1, 0, stats);
    CheckArray("direct-zero/c=10", zero_sum, 3, -1, 10, ok, 1, 10, stats);
    CheckArray("direct-zero/noop/c=11", zero_sum, 3, -1, 11, ok, -1, 11,
               stats);
    CheckArray("direct-zero/noop/c=INT_MAX", zero_sum, 3, -1, kI32Max, ok, -1,
               kI32Max, stats);
    CheckArray("direct-zero/negative-initial/c=-127", zero_sum, 3, -123, -127,
               ok, 1, -127, stats);

    // Genuine negative intermediate: split p=1 -> -1 increments once, then
    // the full weighted call has zero sum and returns 1 without increment.
    const std::vector<std::int32_t> negative_then_zero = {-2, 10, -8};
    CheckArray("negative-intermediate/c=-128", negative_then_zero, 3, 1, -128,
               ok, 1, -127, stats);
    CheckArray("negative-intermediate/c=-1", negative_then_zero, 3, 1, -1, ok,
               1, 0, stats);
    CheckArray("negative-intermediate/c=0", negative_then_zero, 3, 1, 0, ok,
               1, 1, stats);
    CheckArray("negative-intermediate/c=9", negative_then_zero, 3, 1, 9, ok,
               1, 10, stats);
    CheckArray("negative-intermediate/c=10/exhaust", negative_then_zero, 3, 1,
               10, ok, -1, 11, stats);
    CheckArray("negative-intermediate/noop/c=11", negative_then_zero, 3, 1, 11,
               ok, 1, 11, stats);

    // Nonzero weighted result is negative and exits unchanged while counter
    // is negative.  A nonnegative counter repeats it until budget exhaustion.
    const std::vector<std::int32_t> negative_weighted = {2, -1};
    CheckArray("negative-weighted/c=-1", negative_weighted, 2, -1, -1, ok, -1,
               -1, stats);
    CheckArray("negative-weighted/c=0", negative_weighted, 2, -1, 0, ok, -1,
               11, stats);
    CheckArray("negative-weighted/c=10", negative_weighted, 2, -1, 10, ok, -1,
               11, stats);

    // Fixed split point skips increment, including at the accepted minimum.
    const std::vector<std::int32_t> fixed = {0};
    CheckArray("fixed/c=-128", fixed, 1, 0, -128, ok, 0, -128, stats);
    CheckArray("fixed/c=10", fixed, 1, 0, 10, ok, 0, 10, stats);
    CheckArray("fixed/c=INT_MAX/noop", fixed, 1, 0, kI32Max, ok, 0, kI32Max,
               stats);

    // Exhaustion returns a usable-looking but out-of-range value; continuing
    // from that value would be unsafe and is rejected by the checked API.
    const std::vector<std::int32_t> above_count = {1658457780, -2147483647};
    CheckArray("exhaust/above-count/c=10", above_count, 2, 2, 10, ok, 3, 11,
               stats);
    CheckArray("above-count/intermediate/c=9", above_count, 2, 2, 9,
               unsafe_position, 0, 0, stats);
    CheckArray("above-count/intermediate/c=8", above_count, 2, 2, 8,
               unsafe_position, 0, 0, stats);
    const std::vector<std::int32_t> huge_next = {2147483645, 2147483647, 3};
    CheckArray("above-count/huge-next/c=9", huge_next, 3, 3, 9,
               unsafe_position, 0, 0, stats);

    // Signed INT_MIN / -1 faults; all three weighted execution sites reject
    // before performing a host division.
    const std::vector<std::int32_t> trap_piece = {kI32Max, kI32Min};
    CheckArray("division-trap/direct", trap_piece, 2, -1, -1,
               division_overflow, 0, 0, stats);
    CheckArray("division-trap/direct/c=0", trap_piece, 2, -1, 0,
               division_overflow, 0, 0, stats);
    CheckArray("division-trap/left", {kI32Max, kI32Min, 0}, 3, 2, 0,
               division_overflow, 0, 0, stats);
    CheckArray("division-trap/right", {0, 0, kI32Max, kI32Min}, 4, 2, 0,
               division_overflow, 0, 0, stats);

    // Null pointers and out-of-domain lengths/positions/counters.
    CheckArray("null/positive-count", {}, 3, 0, 0, null_values, 0, 0, stats);
    CheckArray("null/negative-initial", {}, 3, -1, -1, null_values, 0, 0,
               stats);
    CheckArray("null/dominates-low-counter", {}, 3, 0, -129, null_values, 0, 0,
               stats);
    CheckArray("invalid-count/-1", {}, -1, -1, 0, invalid_count, 0, 0, stats);
    CheckArray("invalid-count/-2", {}, -2, -1, 10, invalid_count, 0, 0, stats);
    CheckArray("invalid-count/INT_MIN", {}, kI32Min, -1, -1, invalid_count, 0,
               0, stats);
    CheckArray("invalid-initial/n0-positive/c0", {}, 0, 1, 0, invalid_initial,
               0, 0, stats);
    CheckArray("invalid-initial/n0-positive/c11", {}, 0, 1, 11, ok, 1, 11,
               stats);
    CheckArray("invalid-initial/n1-above", {0}, 1, 2, 0, invalid_initial, 0, 0,
               stats);
    CheckArray("invalid-initial/dominates-low-counter", {0}, 1, 2, -129,
               invalid_initial, 0, 0, stats);
    CheckArray("unsupported/c=-129", {0}, 1, 0, -129, unsupported, 0, 0,
               stats);
    CheckArray("unsupported/c=INT_MIN", {0}, 1, 0, kI32Min, unsupported, 0, 0,
               stats);
    CheckArray("unsupported/negative-initial/c=-129", zero_sum, 3, -1, -129,
               unsupported, 0, 0, stats);
    CheckArray("boundary/c=-128/negative-initial", zero_sum, 3, -1, -128, ok,
               1, -128, stats);
    CheckArray("unsupported/n0/c=-129", {}, 0, -1, -129, unsupported, 0, 0,
               stats);
    CheckArray("empty/n0-negative-initial/c=-128", {}, 0, -1, -128, ok, 0,
               -128, stats);
    CheckArray("empty/n0-zero-initial/c=-1", {}, 0, 0, -1, ok, 0, -1, stats);
    CheckArray("empty/n0-INT_MIN-initial/c=-128", {}, 0, kI32Min, -128, ok, 0,
               -128, stats);
    CheckArray("empty/noop/INT_MIN-initial/c=INT_MAX", {}, 0, kI32Min, kI32Max,
               ok, kI32Min, kI32Max, stats);

    // Entry counter > 10 must not dereference even a deliberately invalid
    // non-null sentinel pointer.  This is an address observation only; the
    // pointer is never read by the implementation or the validator.
    const std::int32_t* invalid_pointer =
        reinterpret_cast<const std::int32_t*>(static_cast<std::uintptr_t>(1));
    CheckRawPointer("noop/invalid-pointer/c11", invalid_pointer, 3, 7, 11, ok,
                    7, 11, stats);
    CheckRawPointer("noop/invalid-pointer/negative-count", invalid_pointer, -7,
                    -1, 12, ok, -1, 12, stats);
    CheckRawPointer("noop/invalid-pointer/zero-count", invalid_pointer, 0,
                    kI32Min, kI32Max, ok, kI32Min, kI32Max, stats);
    CheckRawPointer("noop/null/positive-count", nullptr, 3, 0, 11, ok, 0, 11,
                    stats);
    CheckRawPointer("noop/null/negative-count/INT_MIN", nullptr, kI32Min,
                    kI32Max, kI32Max, ok, kI32Max, kI32Max, stats);
}

bool IsLowerHex(const std::string& text) {
    for (char ch : text) {
        if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'))) {
            return false;
        }
    }
    return true;
}

std::uint32_t ParseHex(const std::string& text, std::size_t width,
                       const std::string& context) {
    Require(text.size() == width && IsLowerHex(text),
            context + ": expected fixed-width lowercase hex");
    std::uint32_t result = 0;
    for (char ch : text) {
        const std::uint32_t digit =
            ch <= '9' ? static_cast<std::uint32_t>(ch - '0')
                      : static_cast<std::uint32_t>(ch - 'a' + 10);
        result = (result << 4) | digit;
    }
    return result;
}

std::uint64_t ParseDecimal(const std::string& text, std::uint64_t limit,
                           const std::string& context) {
    Require(!text.empty() && (text.size() == 1 || text[0] != '0'),
            context + ": non-canonical decimal");
    std::uint64_t result = 0;
    for (char ch : text) {
        Require(ch >= '0' && ch <= '9', context + ": non-decimal digit");
        const std::uint64_t digit = static_cast<std::uint64_t>(ch - '0');
        Require(result <= (limit - digit) / 10,
                context + ": decimal overflow");
        result = result * 10 + digit;
    }
    return result;
}

bool ValidGroup(const std::string& text) {
    if (text.empty()) {
        return false;
    }
    for (char ch : text) {
        if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') ||
              ch == '_')) {
            return false;
        }
    }
    return true;
}

std::vector<std::string> Split(const std::string& line, char separator) {
    std::vector<std::string> fields;
    std::size_t start = 0;
    for (;;) {
        const std::size_t position = line.find(separator, start);
        if (position == std::string::npos) {
            fields.push_back(line.substr(start));
            return fields;
        }
        fields.push_back(line.substr(start, position - start));
        start = position + 1;
    }
}

std::vector<std::int32_t> DecodeValues(const std::string& field,
                                      const std::string& context) {
    std::vector<std::int32_t> values;
    if (field == "-") {
        return values;
    }
    std::size_t start = 0;
    for (;;) {
        const std::size_t space = field.find(' ', start);
        const std::size_t end =
            space == std::string::npos ? field.size() : space;
        Require(end > start, context + ": empty value token");
        const std::uint32_t bits =
            ParseHex(field.substr(start, end - start), 8, context + "/value");
        values.push_back(Signed32(bits));
        if (space == std::string::npos) {
            return values;
        }
        start = space + 1;
        Require(start < field.size(), context + ": trailing space");
    }
}

std::string ReadBinary(const std::string& path) {
    std::ifstream input(path, std::ios::binary);
    Require(static_cast<bool>(input), "cannot open frozen TSV: " + path);
    std::string data((std::istreambuf_iterator<char>(input)),
                     std::istreambuf_iterator<char>());
    Require(!input.bad(), "error while reading frozen TSV");
    return data;
}

struct EvidenceStats {
    std::size_t rows = 0;
    std::size_t ok_rows = 0;
    std::size_t invalid_count_rows = 0;
    std::size_t origin_oracle = 0;
    std::size_t origin_probe = 0;
    std::size_t probe_invalid_count = 0;
    std::size_t counter_changed = 0;
    std::size_t negative_value = 0;
    std::size_t value_above_count = 0;
    std::size_t entry_noop = 0;
    std::size_t zero_sum_direct = 0;
    std::size_t negative_intermediate = 0;
    std::size_t fixed_point = 0;
    std::size_t exhausted = 0;
    std::size_t guarded_calls = 0;
};

void ValidateFrozen(const std::string& path, EvidenceStats& stats) {
    const std::string data = ReadBinary(path);
    Require(!data.empty() && data.back() == '\n',
            "frozen TSV must end with LF");
    for (unsigned char ch : data) {
        Require(ch == '\n' || ch == '\t' || (ch >= 0x20 && ch <= 0x7e),
                "frozen TSV is not strict printable LF ASCII");
    }

    const std::string header =
        "id\torigin\tgroup\tcase_id\tcpu_flag\tn_bits\tinitial_bits\t"
        "input_counter_bits\tvalues_bits\tnative_value_bits\t"
        "expected_status_hex\texpected_value_bits\t"
        "expected_final_counter_bits";
    const std::size_t header_end = data.find('\n');
    Require(header_end != std::string::npos &&
                data.substr(0, header_end) == header,
            "frozen TSV header mismatch");

    std::size_t position = header_end + 1;
    std::uint64_t expected_id = 1;
    while (position < data.size()) {
        const std::size_t end = data.find('\n', position);
        Require(end != std::string::npos, "unterminated frozen TSV row");
        const std::string line = data.substr(position, end - position);
        position = end + 1;
        const std::string context =
            "row " + std::to_string(expected_id);
        const std::vector<std::string> fields = Split(line, '\t');
        Require(fields.size() == 13, context + ": field count");
        const std::uint64_t id =
            ParseDecimal(fields[0], kI32Max, context + "/id");
        Require(id == expected_id, context + ": id sequence");
        const std::string& origin = fields[1];
        const std::string& group = fields[2];
        Require(origin == "oracle" || origin == "probe", context + ": origin");
        Require(ValidGroup(group), context + ": group");
        static_cast<void>(
            ParseDecimal(fields[3], 0xffffffffULL, context + "/case-id"));
        Require(fields[4] == "05", context + ": cpu_flag must be 05");

        const std::int32_t count =
            Signed32(ParseHex(fields[5], 8, context + "/n"));
        const std::int32_t initial =
            Signed32(ParseHex(fields[6], 8, context + "/initial"));
        const std::int32_t counter =
            Signed32(ParseHex(fields[7], 8, context + "/input-counter"));
        const std::vector<std::int32_t> values =
            DecodeValues(fields[8], context);
        const std::int32_t native_value =
            Signed32(ParseHex(fields[9], 8, context + "/native-value"));
        const std::uint32_t status_hex =
            ParseHex(fields[10], 2, context + "/expected-status");
        Require(status_hex == 0 || status_hex == 2,
                context + ": unexpected native-evidence status");
        const std::int32_t expected_value =
            Signed32(ParseHex(fields[11], 8, context + "/expected-value"));
        const std::int32_t expected_final =
            Signed32(ParseHex(fields[12], 8, context + "/expected-counter"));
        const Status expected_status =
            status_hex == 0 ? Status::ok : Status::invalid_count;

        if (values.empty()) {
            if (count > 0) {
                Require(origin == "probe" && expected_status == Status::ok &&
                            counter > 10,
                        context + ": positive count without values outside no-op");
            }
        } else {
            Require(count > 0 &&
                        values.size() == static_cast<std::size_t>(count),
                    context + ": values/count mismatch");
        }

        const ReplayResult model =
            Replay(values, count, initial, counter, values.empty());
        Require(model.status == expected_status,
                context + ": replay status mismatch");
        Require(model.value == expected_value &&
                    model.final_counter == expected_final,
                context + ": replay value/final-counter mismatch");
        if (expected_status == Status::ok) {
            Require(native_value == expected_value,
                    context + ": native value != expected");
        } else {
            Require(count < 0 &&
                        native_value ==
                            static_cast<std::int32_t>(
                                static_cast<std::int64_t>(count) / 2) &&
                        expected_value == 0 && expected_final == 0,
                    context + ": rejected negative-count artifact mismatch");
        }

        GuardedArray guarded(values);
        const std::int32_t* pointer = values.empty() ? nullptr : guarded.pointer();
        const WeightedIndexState actual =
            vibra::portable::weighted_index_state_i32(pointer, count, initial,
                                                      counter);
        RequireState(context, actual, expected_status, expected_value,
                     expected_final);
        guarded.VerifyUnchanged();

        ++stats.rows;
        if (origin == "oracle") {
            ++stats.origin_oracle;
        } else {
            ++stats.origin_probe;
        }
        if (expected_status == Status::ok) {
            ++stats.ok_rows;
            if (model.final_counter != counter) {
                ++stats.counter_changed;
            }
            if (model.value < 0) {
                ++stats.negative_value;
            }
            if (model.value > count) {
                ++stats.value_above_count;
            }
        } else {
            ++stats.invalid_count_rows;
            if (origin == "probe") {
                ++stats.probe_invalid_count;
            }
        }
        if (model.entry_noop) {
            ++stats.entry_noop;
        }
        if (model.zero_sum_direct) {
            ++stats.zero_sum_direct;
        }
        if (model.negative_intermediate) {
            ++stats.negative_intermediate;
        }
        if (model.fixed_point) {
            ++stats.fixed_point;
        }
        if (model.exhausted) {
            ++stats.exhausted;
        }
        if (!values.empty()) {
            ++stats.guarded_calls;
        }
        ++expected_id;
    }

    Require(stats.rows == kExpectedRows,
            "unexpected frozen row count " + std::to_string(stats.rows));
    Require(stats.ok_rows == 3327 && stats.invalid_count_rows == 24 &&
                stats.origin_oracle == 3145 && stats.origin_probe == 206 &&
                stats.probe_invalid_count == 18,
            "frozen origin/status census mismatch");
    Require(stats.counter_changed == 2221 && stats.negative_value == 273 &&
                stats.value_above_count == 66 && stats.entry_noop == 278,
            "frozen semantic census mismatch: counter_changed=" +
                std::to_string(stats.counter_changed) +
                " negative_value=" + std::to_string(stats.negative_value) +
                " value_above_count=" +
                std::to_string(stats.value_above_count) +
                " entry_noop=" + std::to_string(stats.entry_noop));
    // 127 rows intentionally have no array storage: 32 accepted n==0
    // oracle rows, 71 null/no-op probe rows, and 24 rejected negative counts.
    Require(stats.guarded_calls == 3224,
            "unexpected count of array-backed evidence rows");
}

void PrintFixedSummary(const FixedStats& fixed, const EvidenceStats& evidence) {
    std::cout << "fixed_api_checks=" << fixed.checks
              << " fixed_guarded_array_checks=" << fixed.guarded_array_checks
              << '\n';
    std::cout << "evidence_rows=" << evidence.rows
              << " ok_rows=" << evidence.ok_rows
              << " invalid_count_rows=" << evidence.invalid_count_rows
              << " origin_oracle=" << evidence.origin_oracle
              << " origin_probe=" << evidence.origin_probe
              << " probe_invalid_count=" << evidence.probe_invalid_count << '\n';
    std::cout << "semantic_coverage counter_changed="
              << evidence.counter_changed
              << " negative_value=" << evidence.negative_value
              << " value_above_count=" << evidence.value_above_count
              << " entry_noop=" << evidence.entry_noop
              << " zero_sum_direct=" << evidence.zero_sum_direct
              << " negative_intermediate=" << evidence.negative_intermediate
              << " fixed_point=" << evidence.fixed_point
              << " exhausted=" << evidence.exhausted << '\n';
}

}  // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 2) {
            std::cerr << "usage: validate_upstream_weighted_state "
                         "<frozen-vectors.tsv>\n";
            return 64;
        }
        FixedStats fixed;
        FixedExpectations(fixed);
        EvidenceStats evidence;
        ValidateFrozen(argv[1], evidence);
#ifdef _WIN32
        const char* guard_kind =
            "VirtualAlloc(PAGE_NOACCESS guards/PAGE_READONLY data)";
        Require(fixed.guarded_array_checks > 0, "no guarded fixed calls");
#else
        const char* guard_kind = "ordinary-vector-cross-compile-only";
#endif
        std::cout << "frozen=" << argv[1] << '\n';
        std::cout << "independent_recomputations=" << evidence.rows
                  << " guarded_evidence_calls=" << evidence.guarded_calls
                  << " guard=" << guard_kind << '\n';
        PrintFixedSummary(fixed, evidence);
        std::cout << "RESULT=PASS\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "RESULT=FAIL: " << error.what() << '\n';
        return 1;
    }
}
