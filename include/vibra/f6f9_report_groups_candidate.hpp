#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace vibra::portable {

// Additive, non-native candidate.  R83 observed a native report queue of 28
// F6 or F9 readings and matched native M/M1/M2 factors bit-for-bit to the
// full queue, oldest fourteen and newest fourteen readings, respectively.
// This class applies that observed group arithmetic to this portable stream's
// own published F6 and F9 values.  It does not reproduce the native upstream
// or write vendor XML.  The older F6ReportFactorAccumulator remains unchanged
// for its existing single-tail API.
struct ReportRawMoments {
    float mean = 0.0f;
    float population_sigma = 0.0f;
    float median = 0.0f;
};

struct ReportGroupFactors {
    ReportRawMoments raw_f6;
    ReportRawMoments raw_f9;
    float f6_m = 0.0f;
    float f6_s = 0.0f;
    float f6_vi = 0.0f;
    float f9_m = 0.0f;
    float f9_s = 0.0f;
    float f9_vi = 0.0f;
    std::size_t first_chronological_index = 0;
    std::size_t count = 0;
};

struct ReportGroupsCandidate {
    static constexpr std::size_t window_pairs = 28;
    static constexpr std::size_t half_pairs = 14;
    bool available = false;
    std::string reason;
    std::uint64_t published_rows = 0;
    std::uint64_t leading_zero_pairs_dropped = 0;
    std::size_t prepared_sample_pairs = 0;
    std::array<float, window_pairs> selected_f6{};
    std::array<float, window_pairs> selected_f9{};
    // Chronological order: groups[0]=M (all), [1]=M1 (oldest), [2]=M2 (newest).
    std::array<ReportGroupFactors, 3> groups{};
};

// Feed each published period exactly once, in order.  Leading pairs with a
// zero F6 or zero F9 are warm-up and do not enter.  Any later zero, negative,
// non-finite or invalid value makes the candidate explicitly unavailable.
// Repeated positive pairs are observations and are retained.  The candidate
// uses a sliding latest-28-pair history; this is a documented portable
// adaptation, not a claim about native queues across report cycles.
class F6F9ReportGroupsAccumulator {
public:
    void add_published(float f6, float f9);
    ReportGroupsCandidate finish() const;

private:
    struct PublishedPair {
        float f6 = 0.0f;
        float f9 = 0.0f;
    };
    std::array<PublishedPair, ReportGroupsCandidate::window_pairs> ring_{};
    std::size_t next_ = 0;
    std::size_t retained_ = 0;
    std::uint64_t prepared_pairs_ = 0;
    bool failed_ = false;
    std::uint64_t failed_at_rows_ = 0;
    std::uint64_t published_rows_ = 0;
    std::uint64_t leading_zero_pairs_ = 0;
    std::string reason_;
};

// JSON serialization only; no vendor XML is produced.
bool write_report_groups_candidate_json(
    const ReportGroupsCandidate& candidate, const std::string& path);

}  // namespace vibra::portable
