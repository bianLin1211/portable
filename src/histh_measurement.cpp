#include "vibra/histh_measurement.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace vibra::portable {
namespace {

std::uint32_t nearest_even_luma(float value) noexcept {
    if (!(value > 0.0f)) return 0u;
    if (value >= 255.0f) return 255u;
    unsigned index = static_cast<unsigned>(value);
    const float fraction = value - static_cast<float>(index);
    if (fraction > 0.5f || (fraction == 0.5f && (index & 1u) != 0u)) ++index;
    return index > 255u ? 255u : index;
}

// Recovered positive F histogram quantizer, applied to this kernel's actual
// processed value. A NaN/invalid value is rejected by returning bin_count.
std::uint32_t f_response_bin(float processed) noexcept {
    if (!(processed > 0.0f) || !std::isfinite(processed)) {
        return static_cast<std::uint32_t>(HisthMeasurement::bin_count);
    }
    float rounded = processed + 0.5f;
    rounded = rounded > 255.0f ? 255.0f : rounded;
    const unsigned bin = static_cast<unsigned>(rounded);
    if (bin == 0u) return static_cast<std::uint32_t>(HisthMeasurement::bin_count);
    return bin > 255u ? 255u : bin;
}

bool finish_series(const std::array<std::uint64_t, 256>& raw,
                   std::array<float, 256>& counts, std::int32_t& peak_bin) noexcept {
    float maximum = 0.0f;
    std::int32_t peak = -1;
    bool any = false;
    for (std::size_t i = 0; i < raw.size(); ++i) {
        const float value = static_cast<float>(raw[i]);
        if (!std::isfinite(value) || value < 0.0f) return false;
        counts[i] = value;
        if (value > 0.0f) any = true;
        if (peak < 0 ? value > 0.0f : value > maximum) {
            maximum = value;
            peak = static_cast<std::int32_t>(i);
        }
    }
    if (!any || peak < 0) return false;
    peak_bin = peak;
    return true;
}

bool make_category(const std::array<std::array<std::uint64_t, 256>, 2>& source,
                   std::uint64_t n_samples, std::uint64_t f_samples,
                   HisthCategorySnapshot& result) noexcept {
    HisthSeriesSnapshot& n = result.n_b0;
    HisthSeriesSnapshot& f = result.f_b0;
    n.n_samples = n_samples;
    f.f_samples = f_samples;
    if (n_samples == 0u || f_samples == 0u) return false;
    return finish_series(source[0], n.n_counts, n.n_peak_bin) &&
           finish_series(source[1], f.f_counts, f.f_peak_bin);
}

}  // namespace

void HisthMeasurement::reset() noexcept {
    for (auto& stratum : counts_) {
        for (auto& series : stratum) series.fill(0u);
    }
    clear_pending();
    n_samples_.fill(0u);
    f_samples_.fill(0u);
    frames_ = 0;
    source_frames_seen_ = 0;
    skipped_frames_ = 0;
    evaluated_lanes_ = 0;
    lanes_per_frame_ = 0;
    first_time_ = 0.0;
    last_time_ = 0.0;
}

void HisthMeasurement::clear_pending() noexcept {
    for (auto& stratum : pending_counts_) {
        for (auto& series : stratum) series.fill(0u);
    }
    pending_n_samples_.fill(0u);
    pending_f_samples_.fill(0u);
}

void HisthMeasurement::set_max_fps(double max_fps) {
    if (!std::isfinite(max_fps) || max_fps < 0.0) {
        throw std::invalid_argument("histH max_fps must be finite and nonnegative");
    }
    max_fps_ = max_fps;
    reset();
}

void HisthMeasurement::observe_lane(const F1xLaneObservation& lane) noexcept {
    if (lane.y < 2u) return;
    const std::size_t stratum = (lane.y & 1u) == 0u ? 0u : 1u;
    const std::uint32_t n_bin = nearest_even_luma(lane.current_luma);
    ++pending_counts_[stratum][0][n_bin];
    ++pending_n_samples_[stratum];
    const std::uint32_t f_bin = f_response_bin(lane.processed_respond);
    if (f_bin < bin_count) {
        ++pending_counts_[stratum][1][f_bin];
        ++pending_f_samples_[stratum];
    }
}

void HisthMeasurement::accept_frame(double source_time_seconds,
                                    std::uint32_t evaluated_lanes) noexcept {
    ++source_frames_seen_;
    bool select = true;
    if (max_fps_ > 0.0 && frames_ != 0u) {
        const double interval = 1.0 / max_fps_;
        const double tolerance = std::max(1e-12, interval * 1e-9);
        select = std::isfinite(source_time_seconds) &&
                 source_time_seconds - last_time_ + tolerance >= interval;
    }
    if (!select) {
        ++skipped_frames_;
        clear_pending();
        return;
    }
    if (frames_ == 0u) {
        first_time_ = source_time_seconds;
        lanes_per_frame_ = evaluated_lanes;
    }
    for (std::size_t stratum = 0; stratum < counts_.size(); ++stratum) {
        for (std::size_t series = 0; series < counts_[stratum].size(); ++series) {
            for (std::size_t bin = 0; bin < bin_count; ++bin) {
                counts_[stratum][series][bin] += pending_counts_[stratum][series][bin];
            }
        }
        n_samples_[stratum] += pending_n_samples_[stratum];
        f_samples_[stratum] += pending_f_samples_[stratum];
    }
    clear_pending();
    last_time_ = source_time_seconds;
    evaluated_lanes_ += evaluated_lanes;
    ++frames_;
}

bool HisthMeasurement::snapshot(std::uint32_t width, std::uint32_t height,
                                HisthMeasurementSnapshot& result) const noexcept {
    if (frames_ < 2u || lanes_per_frame_ == 0u || evaluated_lanes_ == 0u) {
        return false;
    }
    const double duration = last_time_ - first_time_;
    if (!std::isfinite(duration) || !(duration > 0.0)) return false;
    const double fps = static_cast<double>(frames_ - 1u) / duration;
    const float fps32 = static_cast<float>(fps);
    if (!std::isfinite(fps32) || !(fps32 > 0.0f)) return false;

    HisthMeasurementSnapshot candidate{};
    candidate.width = width;
    candidate.height = height;
    candidate.accepted_frames = frames_;
    candidate.source_frames_seen = source_frames_seen_;
    candidate.skipped_by_rate_limit = skipped_frames_;
    if (source_frames_seen_ < frames_ || skipped_frames_ != source_frames_seen_ - frames_) {
        return false;
    }
    candidate.evaluated_lanes_per_frame = evaluated_lanes_ / frames_;
    if (candidate.evaluated_lanes_per_frame != lanes_per_frame_ ||
        candidate.evaluated_lanes_per_frame * frames_ != evaluated_lanes_) {
        return false;
    }
    candidate.first_source_time = first_time_;
    candidate.last_source_time = last_time_;
    candidate.duration_seconds = duration;
    candidate.measurement_fps = fps32;
    candidate.c_fps = fps32;
    candidate.configured_max_fps = max_fps_;
    if (max_fps_ > 0.0) {
        if (!std::isfinite(max_fps_)) return false;
        candidate.sampling_interval_seconds = 1.0 / max_fps_;
        // The sampler can admit a frame a few nanoseconds early because of
        // binary64 timestamp rounding; it cannot raise the configured rate.
        if (static_cast<double>(fps32) > max_fps_ * (1.0 + 1e-5) + 1e-5) return false;
    } else {
        if (source_frames_seen_ != frames_ || skipped_frames_ != 0u) return false;
        candidate.sampling_interval_seconds = 0.0;
    }
    if (!make_category(counts_[0], n_samples_[0], f_samples_[0],
                       candidate.aligned) ||
        !make_category(counts_[1], n_samples_[1], f_samples_[1],
                       candidate.unaligned)) {
        return false;
    }
    result = candidate;
    return true;
}

}  // namespace vibra::portable
