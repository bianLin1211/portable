#include "vibra/native_report_row_histograms.hpp"
#include "vibra/recovered_report_histh_measurement.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <vector>

using vibra::portable::HisthCategorySnapshot;
using vibra::portable::HisthMeasurementSnapshot;
using vibra::portable::NativeReportRowHistograms256;
using vibra::portable::RecoveredReportHisthMeasurement;
using vibra::portable::produce_native_report_row_histograms;

namespace {

int failures = 0;
void check(bool condition, const char* what) {
    if (!condition) {
        std::cerr << "FAIL " << what << "\n";
        ++failures;
    }
}

bool same_bits(float a, float b) {
    return std::memcmp(&a, &b, sizeof(float)) == 0;
}

struct Expected {
    std::array<std::array<std::array<std::uint64_t, 256>, 2>, 2> counts{};
    std::array<std::uint64_t, 2> n_samples{};
    std::array<std::uint64_t, 2> f_samples{};
};

void manual_frame(const std::vector<float>& frame, std::uint32_t width,
                  std::uint32_t height, Expected& expected) {
    for (std::uint32_t y = 2; y + 2 < height; ++y) {
        const std::size_t stratum = (y & 1u) == 0u ? 0u : 1u;
        NativeReportRowHistograms256 row{};
        const std::int32_t split = static_cast<std::int32_t>(width / 2u);
        const std::int32_t left = 0;
        const std::int32_t right = static_cast<std::int32_t>(width);
        check(produce_native_report_row_histograms(frame.data() + std::size_t(y) * width,
                                                   1u, width, split, &left, &right, row),
              "manual producer call");
        expected.n_samples[stratum] += width;
        for (std::size_t bin = 0; bin < 256; ++bin) {
            expected.counts[stratum][0][bin] += row.n_raw[bin];
            expected.counts[stratum][1][bin] += row.f_aux[bin];
            expected.f_samples[stratum] += row.f_aux[bin];
        }
    }
}

void verify_category(const HisthCategorySnapshot& actual, std::size_t stratum,
                     const Expected& expected, std::uint64_t frames, float fps) {
    check(actual.n_b0.n_samples == expected.n_samples[stratum], "N sample count");
    check(actual.f_b0.f_samples == expected.f_samples[stratum], "F sample count");
    std::int32_t expected_n_peak = -1, expected_f_peak = -1;
    std::uint64_t n_peak_count = 0, f_peak_count = 0;
    for (std::size_t bin = 0; bin < 256; ++bin) {
        const float expected_n = static_cast<float>(expected.counts[stratum][0][bin]);
        const float expected_f = static_cast<float>(expected.counts[stratum][1][bin]);
        check(same_bits(actual.n_b0.n_counts[bin], expected_n), "N exact float bins");
        check(same_bits(actual.f_b0.f_counts[bin], expected_f), "F exact float bins");
        if (expected.counts[stratum][0][bin] > n_peak_count) {
            n_peak_count = expected.counts[stratum][0][bin];
            expected_n_peak = static_cast<std::int32_t>(bin);
        }
        if (expected.counts[stratum][1][bin] > f_peak_count) {
            f_peak_count = expected.counts[stratum][1][bin];
            expected_f_peak = static_cast<std::int32_t>(bin);
        }
    }
    check(actual.n_b0.n_peak_bin == expected_n_peak, "first strict N peak bin");
    check(actual.f_b0.f_peak_bin == expected_f_peak, "first strict F peak bin");
    // The XML leaf derives M/S/D from these binary32 bins and cFPS. The
    // portable XML tests independently recompute those three statistics.
    (void)frames;
    (void)fps;
}

}  // namespace

int main() {
    constexpr std::uint32_t width = 13, height = 9;
    std::vector<std::vector<float>> frames(4, std::vector<float>(width * height));
    for (std::size_t f = 0; f < frames.size(); ++f) {
        for (std::uint32_t y = 0; y < height; ++y) {
            for (std::uint32_t x = 0; x < width; ++x) {
                frames[f][y * width + x] = static_cast<float>(
                    (f * 37u + y * y * 13u + x * x * 7u + y * x * 3u) % 251u) +
                    (((x + y) & 1u) != 0u ? 0.5f : 0.0f);
            }
        }
    }
    const double times[4] = {10.0, 10.1, 10.6, 11.1};
    const bool selected[4] = {true, false, true, true};
    RecoveredReportHisthMeasurement measurement;
    measurement.set_max_fps(2.0);
    Expected expected;
    HisthMeasurementSnapshot snapshot;
    check(!measurement.snapshot(width, height, snapshot), "no snapshot before two frames");
    std::uint64_t accepted = 0;
    for (std::size_t f = 0; f < frames.size(); ++f) {
        check(measurement.offer_frame(frames[f].data(), width, height, times[f]), "offer valid frame");
        if (selected[f]) {
            manual_frame(frames[f], width, height, expected);
            ++accepted;
        }
        if (accepted == 1u) check(!measurement.snapshot(width, height, snapshot), "no snapshot after one committed frame");
    }
    check(measurement.snapshot(width, height, snapshot), "snapshot after three committed frames");
    check(snapshot.width == width && snapshot.height == height, "geometry metadata");
    check(snapshot.accepted_frames == 3u, "accepted frame metadata");
    check(snapshot.source_frames_seen == 4u, "offered frame metadata");
    check(snapshot.skipped_by_rate_limit == 1u, "rate-limited frame metadata");
    check(snapshot.evaluated_lanes_per_frame == std::uint64_t(width) * (height - 4u), "interior lanes per frame");
    check(snapshot.first_source_time == 10.0 && snapshot.last_source_time == 11.1, "source-time endpoints");
    check(std::fabs(snapshot.duration_seconds - 1.1) < 1e-12, "source-time duration");
    const float expected_fps = static_cast<float>(2.0 / 1.1);
    check(same_bits(snapshot.measurement_fps, expected_fps), "measured fps");
    check(same_bits(snapshot.c_fps, expected_fps), "cFPS uses measured fps");
    check(snapshot.configured_max_fps == 2.0 && snapshot.sampling_interval_seconds == 0.5, "rate-limit metadata");
    verify_category(snapshot.aligned, 0, expected, accepted, expected_fps);
    verify_category(snapshot.unaligned, 1, expected, accepted, expected_fps);
    check(snapshot.aligned.n_b0.n_counts != snapshot.unaligned.n_b0.n_counts, "row strata measured independently");
    check(snapshot.aligned.n_b0.n_counts != snapshot.aligned.f_b0.f_counts, "N and F use distinct upstream arrays");
    // A rejected sample poisons the pending/final accumulator; reset is the
    // only route back, and reset also clears elapsed source metadata.
    RecoveredReportHisthMeasurement bad;
    check(bad.offer_frame(frames[0].data(), width, height, 0.0), "first valid before invalid");
    check(!bad.offer_frame(frames[1].data(), width - 1u, height, 1.0), "geometry mismatch rejected");
    check(!bad.snapshot(width, height, snapshot), "invalid accumulator unavailable");
    bad.reset();
    check(!bad.offer_frame(nullptr, width, height, 0.0), "null luminance rejected");
    check(!bad.snapshot(width, height, snapshot), "null rejection unavailable");
    bad.reset();
    check(bad.offer_frame(frames[0].data(), width, height, 0.0), "first offering after reset");
    check(!bad.offer_frame(frames[0].data(), width, height, 0.0), "duplicate source time rejected");
    check(!bad.snapshot(width, height, snapshot), "duplicate-time accumulator unavailable");

    RecoveredReportHisthMeasurement unselected_bad;
    unselected_bad.set_max_fps(2.0);
    check(unselected_bad.offer_frame(frames[0].data(), width, height, 0.0), "rate-limited test first frame");
    std::vector<float> out_of_contract = frames[1];
    out_of_contract[2u * width + 1u] = std::numeric_limits<float>::quiet_NaN();
    check(unselected_bad.offer_frame(frames[0].data(), width, height, 0.1), "frame inside minimum interval is skipped");
    check(!unselected_bad.offer_frame(out_of_contract.data(), width, height, 0.6), "out-of-contract selected frame rejected");
    check(!unselected_bad.snapshot(width, height, snapshot), "producer rejection makes histogram unavailable");

    // Frames are supplied by source time only; changing the rate ceiling
    // starts a fresh measurement rather than reusing old counts.
    RecoveredReportHisthMeasurement reset_rate;
    reset_rate.set_max_fps(2.0);
    check(reset_rate.offer_frame(frames[0].data(), width, height, 0.0), "rate reset frame zero");
    check(reset_rate.offer_frame(frames[2].data(), width, height, 0.6), "rate reset frame one");
    reset_rate.set_max_fps(0.0);
    check(reset_rate.accepted_frames() == 0u, "set_max_fps resets accumulator");
    check(!reset_rate.snapshot(width, height, snapshot), "reset rate accumulator unavailable");
    bool threw = false;
    try {
        reset_rate.set_max_fps(-1.0);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    check(threw, "negative max fps rejected");

    if (failures != 0) {
        std::cerr << "recovered report histH measurement vectors: FAIL (" << failures << ")\n";
        return 1;
    }
    std::cout << "recovered report histH measurement vectors: PASS (exact bins, N/F disjoint, source metadata, invalid input)\n";
    return 0;
}
