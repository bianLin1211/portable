#include "vibra/f6_report_factor_accumulator.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <string>

namespace {
using vibra::portable::F6ReportFactorAccumulator;
using vibra::portable::F6ReportFactorCandidate;

int failures = 0;
void check(bool ok, const char* name) {
    if (!ok) {
        ++failures;
        std::cerr << "FAIL " << name << '\n';
    }
}
std::uint32_t bits(float value) {
    std::uint32_t result = 0;
    std::memcpy(&result, &value, sizeof(result));
    return result;
}
float from_bits(std::uint32_t value) {
    float result = 0.0f;
    std::memcpy(&result, &value, sizeof(result));
    return result;
}

// Fourteen readings captured from the native R77 report list.  These are test
// inputs to verify the portable arithmetic, not portable raw production data.
constexpr std::array<std::uint32_t, 14> kNativeWindow = {
    0x3e3e2a95u, 0x3e442742u, 0x3e457c6fu, 0x3e4ed426u, 0x3e5df549u,
    0x3e571f42u, 0x3e5038d9u, 0x3e484c10u, 0x3e438dd3u, 0x3e3d0520u,
    0x3e3904f1u, 0x3e32fc15u, 0x3e2d3b9cu, 0x3e29cee4u};

F6ReportFactorAccumulator native_window() {
    F6ReportFactorAccumulator accumulator;
    accumulator.add_published(-0.0f);  // accepted as a leading zero, not a reading
    for (const auto value : kNativeWindow) accumulator.add_published(from_bits(value));
    return accumulator;
}

void check_available_window(const F6ReportFactorCandidate& candidate, const char* label) {
    check(candidate.available, label);
    check(candidate.reason.empty(), label);
    check(bits(candidate.full_window_mean) == 0x3e42d8bdu, label);
    check(bits(candidate.population_sigma) == 0x3c6a6f31u, label);
    check(bits(candidate.normalized_m) == 0x3e43da8au, label);
    check(bits(candidate.vi) == 0x3d9936e1u, label);
    check(candidate.selected_tail == std::array<float, 14>{
        from_bits(kNativeWindow[0]), from_bits(kNativeWindow[1]),
        from_bits(kNativeWindow[2]), from_bits(kNativeWindow[3]),
        from_bits(kNativeWindow[4]), from_bits(kNativeWindow[5]),
        from_bits(kNativeWindow[6]), from_bits(kNativeWindow[7]),
        from_bits(kNativeWindow[8]), from_bits(kNativeWindow[9]),
        from_bits(kNativeWindow[10]), from_bits(kNativeWindow[11]),
        from_bits(kNativeWindow[12]), from_bits(kNativeWindow[13])}, label);
}

void check_unavailable(const F6ReportFactorCandidate& candidate, const char* reason,
                       std::uint64_t rows, const char* label) {
    check(!candidate.available, label);
    check(candidate.reason == reason, label);
    check(candidate.published_rows == rows, label);
    check(candidate.normalized_m == 0.0f && candidate.population_sigma == 0.0f &&
          candidate.vi == 0.0f, label);
}
}  // namespace

int main() {
    auto baseline_acc = native_window();
    const auto baseline = baseline_acc.finish();
    check_available_window(baseline, "captured window arithmetic");
    check(baseline.published_rows == 15 && baseline.prepared_samples == 14 &&
          baseline.leading_zeros_dropped == 1 && baseline.consecutive_equal_collapsed == 0,
          "baseline counters");

    // A report feed may repeat unchanged binary32 observations.  Such repeats
    // are not new samples, while the original final reading remains retained.
    F6ReportFactorAccumulator repeated;
    repeated.add_published(-0.0f);
    repeated.add_published(from_bits(kNativeWindow[0]));
    repeated.add_published(from_bits(kNativeWindow[0]));
    for (std::size_t i = 1; i < 14; ++i) {
        repeated.add_published(from_bits(kNativeWindow[i]));
        if (i == 5 || i == 13) repeated.add_published(from_bits(kNativeWindow[i]));
    }
    const auto collapsed = repeated.finish();
    check_available_window(collapsed, "equal collapse keeps original sample");
    check(collapsed.consecutive_equal_collapsed == 3, "repeat counter");
    check(collapsed.published_rows == 18 && collapsed.prepared_samples == 14 &&
          collapsed.leading_zeros_dropped == 1, "collapsed counters");

    // Only fourteen trailing change samples enter the candidate.  The older
    // value and unchanged repeats before it must not alter the result.
    F6ReportFactorAccumulator rolling = native_window();
    rolling.add_published(0.25f);
    rolling.add_published(0.25f);
    for (const auto value : kNativeWindow) rolling.add_published(from_bits(value));
    const auto oldest_dropped = rolling.finish();
    check_available_window(oldest_dropped, "older values leave the window");
    check(oldest_dropped.published_rows == 31 && oldest_dropped.prepared_samples == 29 &&
          oldest_dropped.leading_zeros_dropped == 1 &&
          oldest_dropped.consecutive_equal_collapsed == 1, "rolling counters");

    // A new distinct value must displace exactly the oldest reading.
    F6ReportFactorAccumulator shifted = native_window();
    shifted.add_published(0.5f);
    const auto changed = shifted.finish();
    check(changed.available, "rolling window available");
    check(changed.published_rows == 16 && changed.prepared_samples == 15, "rolling counters");
    check(bits(changed.selected_tail[13]) == bits(0.5f), "newest retained");
    check(bits(changed.selected_tail[0]) == kNativeWindow[1], "oldest displaced");

    F6ReportFactorAccumulator short_feed;
    for (std::size_t i = 0; i < 13; ++i) short_feed.add_published(from_bits(kNativeWindow[i]));
    check_unavailable(short_feed.finish(), "fewer than 14 positive change samples", 13,
                      "short feed not zero-filled");

    F6ReportFactorAccumulator late_zero = native_window();
    late_zero.add_published(0.0f);
    late_zero.add_published(1.0f);  // ignored after the failure is recorded
    check_unavailable(late_zero.finish(), "non-leading zero has unknown lifecycle", 16,
                      "late zero rejected");

    F6ReportFactorAccumulator negative;
    negative.add_published(-1.0f);
    negative.add_published(1.0f);
    check_unavailable(negative.finish(), "published f6 is negative", 1, "negative rejected");

    F6ReportFactorAccumulator nan_feed;
    nan_feed.add_published(std::numeric_limits<float>::quiet_NaN());
    check_unavailable(nan_feed.finish(), "published f6 is not finite", 1, "NaN rejected");

    F6ReportFactorAccumulator infinite;
    infinite.add_published(std::numeric_limits<float>::infinity());
    check_unavailable(infinite.finish(), "published f6 is not finite", 1, "infinity rejected");

    F6ReportFactorAccumulator empty;
    check_unavailable(empty.finish(), "fewer than 14 positive change samples", 0,
                      "empty feed unavailable");

    // A large finite reading can overflow the binary32 mean even though the
    // samples themselves are finite.  The unavailable result must be explicit.
    F6ReportFactorAccumulator overflow;
    for (std::size_t i = 0; i < 14; ++i) overflow.add_published(std::numeric_limits<float>::max());
    check(!overflow.finish().available, "overflowing full-window mean rejected");

    const auto output = std::filesystem::current_path() /
                        "f6_report_candidate_validation.json";
    check(vibra::portable::write_f6_report_factor_candidate_json(baseline, output.string()),
          "candidate JSON written");
    std::ifstream input(output, std::ios::binary);
    const std::string json((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    check(json.find("\"schema\":\"vibra.portable-normalized-f6-candidate/v1\"") != std::string::npos,
          "candidate schema");
    check(json.find("\"status\":\"available\"") != std::string::npos, "candidate status");
    check(json.find("\"native_compatible\":false") != std::string::npos, "not native compatible");
    check(json.find("\"M\":{\"value\":0.191263347864151,\"binary32_bits\":\"0x3E43DA8A\"}") !=
          std::string::npos, "normalized M bits in JSON");
    check(json.find("\"S\":{\"value\":0.01430873665958643,\"binary32_bits\":\"0x3C6A6F31\"}") !=
          std::string::npos, "population sigma bits in JSON");
    check(json.find("\"Vi\":{\"value\":0.074811704456806183,\"binary32_bits\":\"0x3D9936E1\"}") !=
          std::string::npos, "Vi bits in JSON");
    std::error_code ignored;
    std::filesystem::remove(output, ignored);

    if (failures) {
        std::cerr << failures << " failures\n";
        return 1;
    }
    std::cout << "PASS f6_report_candidate mean=3e42d8bd sigma=3c6a6f31 m=3e43da8a vi=3d9936e1\n";
    return 0;
}
