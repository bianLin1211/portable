#include "vibra/histh_measurement.hpp"
#include "vibra/histh_pipeline.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
int failures = 0;
void check(bool value, const char* label) {
    if (!value) {
        std::printf("FAIL %s\n", label);
        ++failures;
    }
}

using namespace vibra::portable;

struct Lane { float luma; float response; std::size_t y; };

void feed(HisthMeasurement& m, double time, const std::vector<Lane>& lanes) {
    for (const Lane& item : lanes) {
        F1xLaneObservation observation{};
        observation.current_luma = item.luma;
        observation.processed_respond = item.response;
        observation.x = 3;
        observation.y = item.y;
        m.observe_lane(observation);
    }
    m.accept_frame(time, static_cast<std::uint32_t>(lanes.size()));
}

bool near(float a, float b) { return std::fabs(a - b) < 1e-4f; }
}

int main() {
    HisthMeasurement m;
    HisthMeasurementSnapshot empty{};
    check(!m.snapshot(8, 12, empty), "empty measurement is unavailable");
    feed(m, 5.0, {});
    check(!m.snapshot(8, 12, empty), "zero-lane measurement is unavailable");
    m.reset();
    check(m.accepted_frames() == 0, "reset clears frames");

    const float nan = std::numeric_limits<float>::quiet_NaN();
    const std::vector<Lane> lanes = {
        // Even absolute interior rows: independent ALIGNED stratum.
        {0.0f, 0.0f, 2}, {1.5f, 0.5f, 4}, {2.5f, 1.5f, 6},
        {254.5f, 254.6f, 8}, {255.9f, 1000000.0f, 10},
        {253.5f, 0.49f, 12},
        // Odd rows: independent UNALIGNED stratum.
        {7.5f, 0.5f, 3}, {8.5f, 2.49f, 5}, {0.4f, nan, 7},
        {0.5f, std::numeric_limits<float>::infinity(), 9},
    };
    // A frame accepted without any lane observation contributes no counts.
    // Feeding only after the first frame is intentionally not used here:
    // every accepted frame must carry the same observed lane count.
    for (double t : {5.0, 5.2, 5.4}) feed(m, t, lanes);
    HisthMeasurementSnapshot s{};
    check(m.snapshot(8, 12, s), "controlled 3-frame snapshot available");
    check(s.accepted_frames == 3 && s.evaluated_lanes_per_frame == lanes.size(), "frame and lane totals");
    check(near(s.measurement_fps, 5.0f) && near(s.c_fps, 5.0f), "fps from source time span");
    check(near(static_cast<float>(s.first_source_time), 5.0f) &&
          near(static_cast<float>(s.last_source_time), 5.4f) &&
          near(static_cast<float>(s.duration_seconds), 0.4f), "source window preserved");

    const HisthCategorySnapshot& a = s.aligned;
    const HisthCategorySnapshot& u = s.unaligned;
    const HisthSeriesSnapshot& an = a.n_b0;
    const HisthSeriesSnapshot& af = a.f_b0;
    const HisthSeriesSnapshot& un = u.n_b0;
    const HisthSeriesSnapshot& uf = u.f_b0;
    check(an.n_samples == 18 && af.f_samples == 12, "aligned raw sample counts");
    check(un.n_samples == 12 && uf.f_samples == 6, "unaligned raw sample counts");
    check(an.n_counts[0] == 3.0f && an.n_counts[2] == 6.0f && an.n_counts[253] == 0.0f &&
          an.n_counts[254] == 6.0f && an.n_counts[255] == 3.0f,
          "N nearest-even, ties-to-even, clamp and zero bucket");
    check(af.f_counts[1] == 3.0f && af.f_counts[2] == 3.0f && af.f_counts[255] == 6.0f,
          "F positive half-up response bins and saturation; zero/NaN omitted");
    check(an.n_peak_bin == 2 && af.f_peak_bin == 255, "aligned peaks");
    check(un.n_counts[0] == 6.0f && un.n_counts[8] == 6.0f &&
          uf.f_counts[1] == 3.0f && uf.f_counts[2] == 3.0f,
          "unaligned counts stay independent from aligned");
    check(un.n_peak_bin == 0 && uf.f_peak_bin == 1, "strict first-max peaks on unaligned");
    for (std::size_t i = 0; i < 256; ++i) {
        if (i != 1 && i != 2 && i != 255 && af.f_counts[i] != 0.0f) { check(false, "aligned unexpected F bin"); break; }
        if (i != 0 && i != 2 && i != 254 && i != 255 && an.n_counts[i] != 0.0f) {
            check(false, "aligned unexpected N bin"); break;
        }
    }

    std::string xml, json;
    HisthWallClock start{}, end{};
    check(format_histh_wallclock(std::chrono::system_clock::time_point(std::chrono::seconds(0)), start) &&
          start.compact_utc == "19700101000000" && start.iso_utc == "1970-01-01T00:00:00Z",
          "wall clock formatting");
    end = start;
    check(render_histh_artifacts(s, "7.0", start, end, xml, json), "pipeline renders controlled snapshot");
    const auto a_at = xml.find("<ALIGNED>");
    const auto u_at = xml.find("<UNALIGNED>");
    check(a_at != std::string::npos && u_at != std::string::npos && a_at < u_at, "sections ordered");
    const std::string aligned_xml = xml.substr(a_at, u_at - a_at);
    const std::string unaligned_xml = xml.substr(u_at);
    check(aligned_xml.find("<V h=\"0\" n=\"2\">6.000000</V>") != std::string::npos,
          "aligned XML exposes measured N bin");
    check(aligned_xml.find("<V h=\"1\" n=\"255\">6.000000</V>") != std::string::npos,
          "aligned XML exposes measured F bin");
    check(unaligned_xml.find("<V h=\"0\" n=\"0\">6.000000</V>") != std::string::npos &&
          unaligned_xml.find("<V h=\"0\" n=\"8\">6.000000</V>") != std::string::npos,
          "unaligned XML exposes its distinct measured N counts");
    check(unaligned_xml.find("<V h=\"1\" n=\"2\">3.000000</V>") != std::string::npos &&
          unaligned_xml.find("<V h=\"1\" n=\"255\">0.000000</V>") != std::string::npos,
          "unaligned XML exposes its distinct measured F counts including zero bins");
    check(json.find("\"native_report_equivalent\": false") != std::string::npos &&
          json.find("\"first_time_seconds\": 5") != std::string::npos &&
          json.find("\"raw_sample_count\": 18") != std::string::npos &&
          json.find("\"raw_sample_count\": 12") != std::string::npos,
          "provenance records non-equivalence, source time and raw counts");

    HisthMeasurement bad_lanes;
    feed(bad_lanes, 1.0, lanes);
    std::vector<Lane> fewer(lanes.begin(), lanes.end() - 1);
    feed(bad_lanes, 1.2, fewer);
    feed(bad_lanes, 1.4, lanes);
    check(!bad_lanes.snapshot(8, 12, empty), "varying lane count is rejected");

    HisthMeasurement no_unaligned;
    std::vector<Lane> only_even = {lanes[0], lanes[1], lanes[2], lanes[3], lanes[4], lanes[5]};
    for (double t : {0.0, 0.1}) feed(no_unaligned, t, only_even);
    check(!no_unaligned.snapshot(8, 12, empty), "missing unaligned observations fail snapshot");

    HisthMeasurement one_frame;
    feed(one_frame, 0.0, lanes);
    check(!one_frame.snapshot(8, 12, empty), "one frame has no positive time span");
    HisthMeasurement zero_span;
    feed(zero_span, 0.0, lanes); feed(zero_span, 0.0, lanes);
    check(!zero_span.snapshot(8, 12, empty), "zero time span is rejected");

    // Measurement-rate ceiling: every source frame is offered, but only the
    // first frame and frames at least 1/max_fps after the last selected frame
    // commit their staged observations. Decimal timestamps exercise tolerance.
    HisthMeasurement limited;
    limited.set_max_fps(5.0);
    for (int i = 0; i <= 6; ++i) feed(limited, i / 10.0, lanes);
    HisthMeasurementSnapshot rate{};
    check(limited.snapshot(8, 12, rate), "rate-limited four-frame snapshot available");
    check(rate.accepted_frames == 4 && rate.source_frames_seen == 7 &&
          rate.skipped_by_rate_limit == 3, "rate gate selects 0, 0.2, 0.4, 0.6 s and skips three");
    check(rate.configured_max_fps == 5.0 && rate.sampling_interval_seconds == 0.2,
          "rate configuration and interval retained in snapshot");
    check(rate.first_source_time == 0.0,
          "first selected source time is zero");
    check(std::fabs(rate.last_source_time - 0.6) < 1e-12 &&
          std::fabs(rate.duration_seconds - 0.6) < 1e-12, "selected source window is 0..0.6 s");
    check(near(rate.measurement_fps, 5.0f) && near(rate.c_fps, 5.0f),
          "measured rate comes from selected source timestamps");
    check(rate.aligned.n_b0.n_samples == 24 && rate.aligned.f_b0.f_samples == 16 &&
          rate.unaligned.n_b0.n_samples == 16 && rate.unaligned.f_b0.f_samples == 8,
          "only selected frames contribute to both series and both strata");
    check(near(rate.aligned.n_b0.n_counts[0], 4.0f) &&
          near(rate.aligned.n_b0.n_counts[2], 8.0f) &&
          near(rate.aligned.f_b0.f_counts[255], 8.0f),
          "rate-limited counts exclude skipped frames' staged observations");
    check(render_histh_artifacts(rate, "7.0", start, end, xml, json),
          "pipeline renders rate-limited snapshot");
    check(json.find("\"configured_max_fps\": 5") != std::string::npos &&
          json.find("\"source_frames_seen\": 7") != std::string::npos &&
          json.find("\"histogram_frames_selected\": 4") != std::string::npos &&
          json.find("\"skipped_by_rate_limit\": 3") != std::string::npos &&
          json.find("\"policy\": \"source_time_min_interval\"") != std::string::npos &&
          json.find("\"window\": \"selected_histogram_frames_single_pass\"") != std::string::npos,
          "provenance discloses configured ceiling and selected/skipped source counts");

    limited.set_max_fps(0.0);
    check(limited.accepted_frames() == 0 && limited.max_fps() == 0.0,
          "reconfiguring resets accumulator and disables ceiling");
    for (int i = 0; i <= 3; ++i) feed(limited, 0.05 + i * 0.1, lanes);
    check(limited.snapshot(8, 12, rate) && rate.accepted_frames == 4 &&
          rate.skipped_by_rate_limit == 0 && rate.configured_max_fps == 0.0 &&
          rate.sampling_interval_seconds == 0.0, "zero ceiling retains all frames");
    limited.set_max_fps(5.0);
    limited.reset();
    check(limited.max_fps() == 5.0 && limited.accepted_frames() == 0,
          "reset preserves rate configuration but clears its accumulator");
    bool rejected_negative = false, rejected_nan = false;
    try { limited.set_max_fps(-1.0); } catch (const std::invalid_argument&) { rejected_negative = true; }
    try { limited.set_max_fps(nan); } catch (const std::invalid_argument&) { rejected_nan = true; }
    check(rejected_negative && rejected_nan && limited.accepted_frames() == 0,
          "invalid ceilings throw without changing measurement state");

    std::printf(failures == 0 ? "PASS histh_measurement\n" : "FAIL histh_measurement: %d\n", failures);
    return failures == 0 ? 0 : 1;
}
