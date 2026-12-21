#pragma once

#include "vibra/f1x.hpp"
#include "vibra/f1x_ring.hpp"
#include "vibra/recovered_report_histh_measurement.hpp"
#include "vibra/frame.hpp"
#include "vibra/frame_spectrum.hpp"
#include "vibra/period_stats.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace vibra::portable {

// Values released for one frame of the observed default 640x480-style stream.
// The frame index is zero-based and counts accepted calls, not skipped input.
struct DefaultStreamFrame {
    std::uint64_t frame_index = 0;
    F1xStatistics f1x{};
    float f1x_ratio = 0.0f;
    // Current published F1X ratio minus the previous frame's ratio. The
    // previous register starts at zero.
    float f1x_delta = 0.0f;
    // Native id=176 and id=177 scalar publications. The denominator fallback
    // for mean_current is one; mean_respond is zero with no responding lanes.
    float mean_current = 0.0f;
    float mean_respond = 0.0f;
    // Present only on a frame that published a negative-to-positive crossing.
    // It is the newly published value, not the last value retained by config.
    std::optional<PeriodPublication> period_publication;
    // Number of F1X releases written to the frequency history after this frame.
    std::size_t f1x_history_releases = 0;
};

// The stream reproduces the observed default F1X->frequency->ProcDT path.
// Experimental input and scalar-kernel branches are intentionally not part
// of this production analyzer.

// Stateful, allocation-contained reconstruction of the default path shared by
// the captured stream:
//
//   BGR24 frame -> mono_f32 -> default F1X statistics
//       |-> published ratio -> 128-entry history -> FFT / F5X / histogram
//       `-> published ratio -> ProcDT biquad -> period banks -> F6..F9
//
// The temporal startup ordering is part of the observed native stream. The
// first accepted frame computes F1X and calls ProcDT but does not enter the
// FFT history. Later frames enter the history and advance ProcDT normally.
// Once during startup, about 100 ms after the first ProcDT call, the process
// resets the statistic pools and crossing anchor while retaining the biquad
// history. The accepted frame depends on the supplied clock, not on a fixed
// frame ordinal (native captures show the second and fourth calls).
// The caller must supply engine seconds just as update_period_tracker()
// requires: this class does not synthesize a media clock from frame indices.
//
// Width must be >= 8, a multiple of eight, height >= 5, and the image size
// must fit in size_t. Invalid geometry throws std::invalid_argument; storage
// allocation may throw std::bad_alloc. push() rejects invalid inputs without
// changing state. This is a default-configuration scalar implementation, not
// a scheduler and not a complete SDK.
class DefaultStreamAnalyzer final {
public:
    // An analyzer is an owning value snapshot. Copying duplicates the current
    // state without sharing mutable storage; moving transfers state without
    // allocating. The moved-from object is valid only for destruction or a
    // whole-object assignment from another analyzer.
    DefaultStreamAnalyzer(const DefaultStreamAnalyzer&) = default;
    DefaultStreamAnalyzer(DefaultStreamAnalyzer&&) noexcept = default;
    DefaultStreamAnalyzer& operator=(const DefaultStreamAnalyzer&) = default;
    DefaultStreamAnalyzer& operator=(DefaultStreamAnalyzer&&) noexcept = default;
    ~DefaultStreamAnalyzer() = default;

    explicit DefaultStreamAnalyzer(std::uint32_t width, std::uint32_t height,
                                   PeriodBiquadTaps period_taps =
                                       observed_period_taps());

    // Coefficients of the enabled second ProcDT stage in the captured default
    // stream. The first observed stage was an identity configuration.
    static PeriodBiquadTaps observed_period_taps() noexcept;

    std::uint32_t width() const noexcept { return width_; }
    std::uint32_t height() const noexcept { return height_; }
    std::uint64_t frame_count() const noexcept { return frame_count_; }
    // Clear all stream history, including the previous luminance image,
    // published-ratio register, FFT ring and ProcDT state. Configuration
    // geometry and coefficients remain unchanged.
    void reset() noexcept;

    // Snapshot of the recovered native report-row producer run on this
    // analyzer's actual luminance frames. False means unavailable (fewer than
    // two committed frames, rejected upstream samples, invalid clock, or an
    // empty stratum/series); the caller must not publish a histogram.
    bool histh_snapshot(HisthMeasurementSnapshot& output) const noexcept {
        return histh_.snapshot(width_, height_, output);
    }
    // Configure the histogram-only source-time sampling ceiling. Zero keeps
    // the default all-frames measurement; changing it resets only histh_.
    void set_histh_max_fps(double max_fps) { histh_.set_max_fps(max_fps); }

    // Process one tightly packed BGR24 frame at the supplied engine time.
    // Returns nullopt for a geometry mismatch, non-finite timestamp, or a
    // timestamp not strictly later than the previous accepted timestamp.
    // A rejected call leaves every state register unchanged. A frame of the
    // right dimensions is always accepted if its timestamp is valid; a zero
    // F1X ratio or absent period publication is a valid result, not failure.
    // May propagate std::bad_alloc before mutating state.
    std::optional<DefaultStreamFrame> push(const Bgr24Frame& frame,
                                           double elapsed_seconds);

    // Optional spatial diagnostic on the same default full-frame F1X path.
    // The caller owns the 256-entry uint32 LUT and any requested uint32 output
    // images (width * height entries each). The kernel writes mapped values to
    // selected lanes in rows 2..height-3, exactly as documented by
    // F1xMappedOutputs; border rows and unselected lanes are untouched. A null
    // map pointer is identical to push(). Invalid map pointers, geometry,
    // timestamps or non-finite values return nullopt without advancing the
    // analyzer and leave the map buffers unchanged. This exposes an existing
    // verified F1X output only: the scalar stream, history and ProcDT results
    // are unchanged, and the caller chooses the LUT rather than receiving a
    // reconstructed native Aura/colour configuration.
    std::optional<DefaultStreamFrame> push_with_mapped(
        const Bgr24Frame& frame, double elapsed_seconds,
        const F1xMappedOutputs* mapped);

    // Analyze the current 128-entry FFT history. Returns false and clears
    // output before the first post-bootstrap F1X release. On the captured
    // rotations this result is bit-exact against the native spectrum/F5X.
    bool analyze_spectrum(FrameSpectrum128& output) const noexcept;

    const F1xRatioRing128& fft_history() const noexcept { return history_; }
    const PeriodTrackerState& period_state() const noexcept { return period_; }
    // Values retained after the latest accepted publication. Initially zero.
    const PeriodPublication& last_period_publication() const noexcept {
        return last_period_;
    }

private:
    std::uint32_t width_;
    std::uint32_t height_;
    std::size_t pixel_count_;
    PeriodBiquadTaps period_taps_;
    std::vector<float> previous_;
    F1xRatioRing128 history_{};
    PeriodTrackerState period_{};
    PeriodPublication last_period_{};
    float previous_ratio_ = 0.0f;
    double last_timestamp_ = 0.0;
    std::size_t history_releases_ = 0;
    std::uint64_t frame_count_ = 0;
    double period_warmup_start_ = 0.0;
    bool period_warmup_reset_done_ = false;
    RecoveredReportHisthMeasurement histh_{};
};

} // namespace vibra::portable
