#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace vibra::portable {

// A report-factor candidate computed from this portable stream's own published
// F6 readings.  The arithmetic was recovered from one native F6 report update
// (R77): a double-precision full-window sum rounded to binary32 for the mean,
// population sigma with binary32 centred differences, and the binary32 average
// of the two middle ordered values.  This is not a native raw F6 producer and
// does not emit a vendor report or claim native-compatible measurements.
struct F6ReportFactorCandidate {
    static constexpr std::size_t window_size = 14;
    bool available = false;
    std::string reason;
    std::uint64_t published_rows = 0;
    std::uint64_t leading_zeros_dropped = 0;
    std::uint64_t consecutive_equal_collapsed = 0;
    std::size_t prepared_samples = 0;
    std::array<float, window_size> selected_tail{};
    float full_window_mean = 0.0f;
    float population_sigma = 0.0f;
    float normalized_m = 0.0f;
    float vi = 0.0f;
};

// Feed only rows whose period_published flag is set.  Leading zero readings
// are ignored, consecutive equal binary32 readings are collapsed, and a
// non-leading zero or invalid reading makes the result unavailable.  Such a
// result must not be zero-filled or presented as a measurement.
class F6ReportFactorAccumulator {
public:
    void add_published(float f6);
    F6ReportFactorCandidate finish() const;

private:
    std::array<float, F6ReportFactorCandidate::window_size> tail_{};
    std::size_t tail_count_ = 0;
    std::size_t next_ = 0;
    std::uint32_t previous_positive_bits_ = 0;
    bool have_previous_positive_ = false;
    bool failed_ = false;
    std::uint64_t failed_at_rows_ = 0;
    std::uint64_t published_rows_ = 0;
    std::uint64_t leading_zeros_ = 0;
    std::uint64_t collapsed_ = 0;
    std::uint64_t positive_changes_ = 0;
    std::string reason_;
};

// Write the non-native candidate JSON.  Returns false if path cannot be
// opened or written.  No vendor XML is produced by this function.
bool write_f6_report_factor_candidate_json(
    const F6ReportFactorCandidate& candidate, const std::string& path);

}  // namespace vibra::portable
