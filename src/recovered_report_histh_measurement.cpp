#include "vibra/recovered_report_histh_measurement.hpp"

#include "vibra/native_report_row_histograms.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace vibra::portable {
namespace {

using RawBins = std::array<std::uint64_t, HisthMeasurement::bin_count>;

bool finish_series(const RawBins& source,
                   std::array<float, HisthMeasurement::bin_count>& counts,
                   std::int32_t& peak_bin) noexcept {
    float maximum = 0.0f;
    std::int32_t peak = -1;
    for (std::size_t i = 0; i < source.size(); ++i) {
        const float value = static_cast<float>(source[i]);
        if (!std::isfinite(value) || value < 0.0f) return false;
        counts[i] = value;
        if (peak < 0 ? value > 0.0f : value > maximum) {
            maximum = value;
            peak = static_cast<std::int32_t>(i);
        }
    }
    if (peak < 0) return false;
    peak_bin = peak;
    return true;
}

bool finish_category(const RawBins& n, const RawBins& f,
                     std::uint64_t n_samples, std::uint64_t f_samples,
                     HisthCategorySnapshot& result) noexcept {
    if (n_samples == 0u || f_samples == 0u) return false;
    result.n_b0.n_samples = n_samples;
    result.f_b0.f_samples = f_samples;
    return finish_series(n, result.n_b0.n_counts, result.n_b0.n_peak_bin) &&
           finish_series(f, result.f_b0.f_counts, result.f_b0.f_peak_bin);
}

}  // namespace

void RecoveredReportHisthMeasurement::reset() noexcept {
    for (auto& stratum : counts_) {
        for (auto& series : stratum) series.fill(0u);
    }
    n_samples_.fill(0u);
    f_samples_.fill(0u);
    frames_ = 0;
    source_frames_seen_ = 0;
    skipped_frames_ = 0;
    lanes_per_frame_ = 0;
    first_time_ = 0.0;
    last_time_ = 0.0;
    width_ = 0;
    height_ = 0;
    have_geometry_ = false;
    invalid_ = false;
}

void RecoveredReportHisthMeasurement::set_max_fps(double max_fps) {
    if (!std::isfinite(max_fps) || max_fps < 0.0) {
        throw std::invalid_argument("recovered histH max_fps must be finite and nonnegative");
    }
    max_fps_ = max_fps;
    reset();
}

bool RecoveredReportHisthMeasurement::offer_frame(
    const float* luminance, std::uint32_t width, std::uint32_t height,
    double source_time_seconds) noexcept {
    if (invalid_) return false;
    if (luminance == nullptr || width < 3u || height < 5u ||
        width > static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max()) ||
        !std::isfinite(source_time_seconds)) {
        invalid_ = true;
        return false;
    }
    if (have_geometry_) {
        if (width != width_ || height != height_) {
            invalid_ = true;
            return false;
        }
    } else {
        width_ = width;
        height_ = height;
        have_geometry_ = true;
        const std::uint64_t w = width;
        const std::uint64_t rows = static_cast<std::uint64_t>(height) - 4u;
        if (w > std::numeric_limits<std::uint64_t>::max() / rows) {
            invalid_ = true;
            return false;
        }
        lanes_per_frame_ = w * rows;
    }
    if (frames_ != 0u && !(source_time_seconds > last_time_)) {
        invalid_ = true;
        return false;
    }

    ++source_frames_seen_;
    bool select = true;
    if (max_fps_ > 0.0 && frames_ != 0u) {
        const double interval = 1.0 / max_fps_;
        const double tolerance = std::max(1e-12, interval * 1e-9);
        select = source_time_seconds - last_time_ + tolerance >= interval;
    }
    if (!select) {
        ++skipped_frames_;
        return true;
    }

    std::array<std::array<RawBins, 2>, 2> pending{};
    std::array<std::uint64_t, 2> pending_n_samples{};
    std::array<std::uint64_t, 2> pending_f_samples{};
    const std::int32_t split = static_cast<std::int32_t>(width / 2u);
    const std::int32_t left = 0;
    const std::int32_t right = static_cast<std::int32_t>(width);
    const std::size_t stride = width;

    for (std::uint32_t y = 2u; y + 2u < height; ++y) {
        const std::size_t stratum = (y & 1u) == 0u ? 0u : 1u;
        NativeReportRowHistograms256 row{};
        if (!produce_native_report_row_histograms(
                luminance + static_cast<std::size_t>(y) * stride, 1u,
                stride, split, &left, &right, row)) {
            invalid_ = true;
            return false;
        }
        pending_n_samples[stratum] += width;
        for (std::size_t bin = 0; bin < bin_count; ++bin) {
            pending[stratum][0][bin] += row.n_raw[bin];
            pending[stratum][1][bin] += row.f_aux[bin];
            pending_f_samples[stratum] += row.f_aux[bin];
        }
    }

    if (frames_ == 0u) first_time_ = source_time_seconds;
    for (std::size_t stratum = 0; stratum < 2u; ++stratum) {
        for (std::size_t bin = 0; bin < bin_count; ++bin) {
            counts_[stratum][0][bin] += pending[stratum][0][bin];
            counts_[stratum][1][bin] += pending[stratum][1][bin];
        }
        n_samples_[stratum] += pending_n_samples[stratum];
        f_samples_[stratum] += pending_f_samples[stratum];
    }
    last_time_ = source_time_seconds;
    ++frames_;
    return true;
}

bool RecoveredReportHisthMeasurement::snapshot(
    std::uint32_t width, std::uint32_t height,
    HisthMeasurementSnapshot& result) const noexcept {
    if (invalid_ || frames_ < 2u || !have_geometry_ ||
        width != width_ || height != height_ || lanes_per_frame_ == 0u) {
        return false;
    }
    const double duration = last_time_ - first_time_;
    if (!std::isfinite(duration) || !(duration > 0.0)) return false;
    const float fps = static_cast<float>(static_cast<double>(frames_ - 1u) / duration);
    if (!std::isfinite(fps) || !(fps > 0.0f)) return false;

    HisthMeasurementSnapshot candidate{};
    candidate.width = width;
    candidate.height = height;
    candidate.accepted_frames = frames_;
    candidate.source_frames_seen = source_frames_seen_;
    candidate.skipped_by_rate_limit = skipped_frames_;
    if (source_frames_seen_ < frames_ ||
        skipped_frames_ != source_frames_seen_ - frames_ ||
        lanes_per_frame_ > std::numeric_limits<std::uint64_t>::max() / frames_) {
        return false;
    }
    candidate.evaluated_lanes_per_frame = lanes_per_frame_;
    candidate.first_source_time = first_time_;
    candidate.last_source_time = last_time_;
    candidate.duration_seconds = duration;
    candidate.measurement_fps = fps;
    candidate.c_fps = fps;
    candidate.configured_max_fps = max_fps_;
    if (max_fps_ > 0.0) {
        candidate.sampling_interval_seconds = 1.0 / max_fps_;
        if (static_cast<double>(fps) > max_fps_ * (1.0 + 1e-5) + 1e-5) return false;
    } else {
        candidate.sampling_interval_seconds = 0.0;
    }

    RawBins aligned_n{}, aligned_f{}, unaligned_n{}, unaligned_f{};
    for (std::size_t stratum = 0; stratum < 2u; ++stratum) {
        for (std::size_t bin = 0; bin < bin_count; ++bin) {
            if (stratum == 0u) {
                aligned_n[bin] = counts_[0][0][bin];
                aligned_f[bin] = counts_[0][1][bin];
            } else {
                unaligned_n[bin] = counts_[1][0][bin];
                unaligned_f[bin] = counts_[1][1][bin];
            }
        }
    }
    if (!finish_category(aligned_n, aligned_f, n_samples_[0], f_samples_[0],
                         candidate.aligned) ||
        !finish_category(unaligned_n, unaligned_f, n_samples_[1], f_samples_[1],
                         candidate.unaligned)) {
        return false;
    }
    result = candidate;
    return true;
}

}  // namespace vibra::portable
