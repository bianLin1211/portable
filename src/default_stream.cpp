#include "vibra/default_stream.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace vibra::portable {
namespace {

std::size_t checked_pixel_count(std::uint32_t width,
                                std::uint32_t height) {
    if (width < 8u || width % 8u != 0u || height < 5u) {
        throw std::invalid_argument(
            "default stream requires width >= 8, width divisible by 8, "
            "and height >= 5");
    }
    const std::size_t w = static_cast<std::size_t>(width);
    const std::size_t h = static_cast<std::size_t>(height);
    if (w > std::numeric_limits<std::size_t>::max() / h) {
        throw std::invalid_argument("default stream image dimensions overflow");
    }
    return w * h;
}

float rounded_mean_current(const F1xStatistics& statistics) noexcept {
    const float denominator = static_cast<float>(
        statistics.evaluated_lanes > 1u ? statistics.evaluated_lanes : 1u);
    volatile float sum = statistics.sum_current;
    volatile float divisor = denominator;
    volatile float quotient = sum / divisor;
    return quotient;
}

float rounded_mean_respond(const F1xStatistics& statistics) noexcept {
    if (statistics.respond_lanes == 0u) return 0.0f;
    volatile float sum = statistics.sum_respond;
    volatile float divisor = static_cast<float>(statistics.respond_lanes);
    volatile float quotient = sum / divisor;
    return quotient;
}

} // namespace

PeriodBiquadTaps DefaultStreamAnalyzer::observed_period_taps() noexcept {
    PeriodBiquadTaps taps{};
    taps.a0 = 0.6389456987380981f;
    taps.a1 = -1.2778913974761963f;
    taps.a2 = 0.6389456987380981f;
    taps.b1 = -1.1429804563522339f;
    taps.b2 = 0.412801593542099f;
    return taps;
}

DefaultStreamAnalyzer::DefaultStreamAnalyzer(std::uint32_t width,
                                             std::uint32_t height,
                                             PeriodBiquadTaps period_taps)
    : width_(width),
      height_(height),
      pixel_count_(checked_pixel_count(width, height)),
      period_taps_(period_taps),
      previous_(pixel_count_, 0.0f) {}

void DefaultStreamAnalyzer::reset() noexcept {
    std::fill(previous_.begin(), previous_.end(), 0.0f);
    reset_f1x_ratio_ring(history_);
    reset_period_tracker(period_, 0.0);
    last_period_ = PeriodPublication{};
    previous_ratio_ = 0.0f;
    last_timestamp_ = 0.0;
    history_releases_ = 0;
    frame_count_ = 0;
    period_warmup_start_ = 0.0;
    period_warmup_reset_done_ = false;
    histh_.reset();
}

std::optional<DefaultStreamFrame> DefaultStreamAnalyzer::push(
    const Bgr24Frame& frame, double elapsed_seconds) {
    return push_with_mapped(frame, elapsed_seconds, nullptr);
}

std::optional<DefaultStreamFrame> DefaultStreamAnalyzer::push_with_mapped(
    const Bgr24Frame& frame, double elapsed_seconds,
    const F1xMappedOutputs* mapped) {
    if (frame.width() != width_ || frame.height() != height_ ||
        !std::isfinite(elapsed_seconds)) {
        return std::nullopt;
    }
    if (frame_count_ != 0u && !(elapsed_seconds > last_timestamp_)) {
        return std::nullopt;
    }

    // All input preparation and allocation happen before any state mutation.
    // On success the kernel advances the previous-image state in place.
    const std::vector<float> luminance = mono_f32_from_bgr24(frame);
    F1xStatistics statistics{};
    if (!f1x_statistics_observed(luminance.data(), previous_.data(), width_, height_,
                                 statistics, mapped, nullptr, nullptr)) {
        return std::nullopt;
    }
    // The recovered row producer consumes the actual binary32 luminance
    // samples produced above. A producer rejection marks histH unavailable;
    // it does not change the other default-stream metrics.
    (void)histh_.offer_frame(luminance.data(), width_, height_, elapsed_seconds);

    const float ratio = f1x_ratio(statistics);
    volatile float delta = ratio - previous_ratio_;

    DefaultStreamFrame result{};
    result.frame_index = frame_count_;
    result.f1x = statistics;
    result.f1x_ratio = ratio;
    result.f1x_delta = delta;
    result.mean_current = rounded_mean_current(statistics);
    result.mean_respond = rounded_mean_respond(statistics);

    // The first frame bootstraps F1X and is not consumed by the FFT history.
    if (frame_count_ != 0u) {
        push_f1x_ratio(history_, ratio);
        ++history_releases_;
    }
    result.f1x_history_releases = history_releases_;

    if (frame_count_ == 0u) {
        reset_period_tracker(period_, elapsed_seconds);
        period_warmup_start_ = elapsed_seconds;
    } else if (!period_warmup_reset_done_ &&
               elapsed_seconds - period_warmup_start_ >= 0.1 - 1e-12) {
        // ProcDT's native boundary traces clear only the statistics bank once
        // the engine clock crosses 1.5 seconds during startup.  The filter
        // keeps running, but the crossing origin moves to this frame's time.
        // Native journals cross this boundary at call 1 with an engine clock
        // near 1.447 s or 1.590 s, and at call 3 in the lin run at 1.511 s.
        reset_period_statistics(period_, elapsed_seconds);
        period_warmup_reset_done_ = true;
    }
    result.period_publication =
        update_period_tracker(period_, period_taps_, ratio, elapsed_seconds);
    if (result.period_publication) {
        last_period_ = *result.period_publication;
    }

    previous_ratio_ = ratio;
    last_timestamp_ = elapsed_seconds;
    ++frame_count_;
    return result;
}

bool DefaultStreamAnalyzer::analyze_spectrum(FrameSpectrum128& output) const noexcept {
    if (!history_.primed) {
        output = FrameSpectrum128{};
        return false;
    }
    return analyze_frame_spectrum_128(
        history_.samples.data(),
        static_cast<std::ptrdiff_t>(history_.rotation), output);
}

} // namespace vibra::portable
