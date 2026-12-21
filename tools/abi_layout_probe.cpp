// Compile against the public headers to inspect the target's data-model facts.
// This is a diagnostic inventory for one toolchain, not an installation gate
// or a promise that C++ layouts are portable.
#include <vibra/aura.hpp>
#include <vibra/aura_front.hpp>
#include <vibra/aura_interior_centroid.hpp>
#include <vibra/aura_record.hpp>
#include <vibra/derived.hpp>
#include <vibra/default_stream.hpp>
#include <vibra/engine_clock.hpp>
#include <vibra/f1x.hpp>
#include <vibra/f1x_ring.hpp>
#include <vibra/fft_twiddles.hpp>
#include <vibra/frame.hpp>
#include <vibra/frame_spectrum.hpp>
#include <vibra/gaussian_kernel.hpp>
#include <vibra/gaussian_sample.hpp>
#include <vibra/grid_average.hpp>
#include <vibra/histogram.hpp>
#include <vibra/index_state.hpp>
#include <vibra/interior_gap.hpp>
#include <vibra/neighbor_pruning.hpp>
#include <vibra/nonzero_columns.hpp>
#include <vibra/nonzero_erosion.hpp>
#include <vibra/nonzero_rows.hpp>
#include <vibra/pair_ramp.hpp>
#include <vibra/period_stats.hpp>
#include <vibra/platform_clock.hpp>
#include <vibra/profile_summary.hpp>
#include <vibra/shape_response.hpp>
#include <vibra/signed_spread.hpp>
#include <vibra/sliding_mean.hpp>
#include <vibra/spectrum.hpp>
#include <vibra/threshold_mask.hpp>
#include <vibra/threshold_matrix.hpp>
#include <vibra/timed_default_stream.hpp>
#include <vibra/weighted_center.hpp>
#include <vibra/zero_neighbor_mark.hpp>

#include <cstddef>
#include <cstdint>
#include <iostream>

using namespace vibra::portable;

#define VIBRA_TYPE(T) \
    std::cout << "type\t" #T "\t" << sizeof(T) << "\t" << alignof(T) << '\n'
#define VIBRA_FIELD(T, F) \
    std::cout << "field\t" #T "\t" #F "\t" << offsetof(T, F) << '\n'

int main() {
    std::cout << "vibra-layout-v1\n";
    std::cout << "data-model\tint=" << sizeof(int)
              << "\tpointer=" << sizeof(void*) << "\tfloat=" << sizeof(float)
              << "\tdouble=" << sizeof(double)
              << "\tsize_t=" << sizeof(std::size_t)
              << "\tmax_align_t=" << alignof(std::max_align_t) << '\n';

    VIBRA_TYPE(AuraLine);
    VIBRA_TYPE(AuraPoint);
    VIBRA_TYPE(AuraDefaultResult);
    VIBRA_TYPE(AuraNativeRowScalars);
    VIBRA_TYPE(DefaultStreamFrame);
    VIBRA_TYPE(DefaultStreamAnalyzer);
    VIBRA_TYPE(derived::PleasureFactors);
    VIBRA_TYPE(derived::FatigueFactors);
    VIBRA_TYPE(derived::InformationEnergy);
    VIBRA_TYPE(derived::FatigueState);
    VIBRA_TYPE(EngineFrameClock);
    VIBRA_TYPE(F1xStatistics);
    VIBRA_TYPE(F1xMappedOutputs);
    VIBRA_TYPE(F1xRatioRing128);
    VIBRA_TYPE(FftTwiddles128);
    VIBRA_TYPE(Bgr24Frame);
    VIBRA_TYPE(FrequencyHistogram256);
    VIBRA_TYPE(FrameSpectrum128);
    VIBRA_TYPE(Histogram256);
    VIBRA_TYPE(NormalizedHistogram256);
    VIBRA_TYPE(WeightedIndexStateStatus);
    VIBRA_TYPE(WeightedIndexState);
    VIBRA_TYPE(PeriodBiquadTaps);
    VIBRA_TYPE(PeriodBiquadState);
    VIBRA_TYPE(PeriodWindowMoments);
    VIBRA_TYPE(PeriodStatBank100);
    VIBRA_TYPE(PeriodTrackerState);
    VIBRA_TYPE(PeriodPublication);
    VIBRA_TYPE(PlatformCounterReading);
    VIBRA_TYPE(ShiftedProfileSummary);
    VIBRA_TYPE(SpectrumTension);
    VIBRA_TYPE(TimedDefaultStreamAnalyzer);

    VIBRA_FIELD(AuraLine, width_left);
    VIBRA_FIELD(AuraLine, width_right);
    VIBRA_FIELD(AuraLine, color_left);
    VIBRA_FIELD(AuraLine, color_right);
    VIBRA_FIELD(AuraPoint, x);
    VIBRA_FIELD(AuraPoint, y);
    VIBRA_FIELD(AuraDefaultResult, center_column);
    VIBRA_FIELD(AuraDefaultResult, center_position);
    VIBRA_FIELD(AuraDefaultResult, grid);
    VIBRA_FIELD(AuraDefaultResult, boundary);
    VIBRA_FIELD(AuraDefaultResult, left_extent);
    VIBRA_FIELD(AuraDefaultResult, right_extent);
    VIBRA_FIELD(AuraDefaultResult, left_curve);
    VIBRA_FIELD(AuraDefaultResult, right_curve);
    VIBRA_FIELD(AuraNativeRowScalars, int00_to_28);
    VIBRA_FIELD(AuraNativeRowScalars, float48);
    VIBRA_FIELD(AuraNativeRowScalars, float52);
    VIBRA_FIELD(AuraNativeRowScalars, int56_to_68);
    VIBRA_FIELD(AuraNativeRowScalars, color_left);
    VIBRA_FIELD(AuraNativeRowScalars, color_right);
    VIBRA_FIELD(AuraNativeRowScalars, float80);
    VIBRA_FIELD(AuraNativeRowScalars, float84);
    VIBRA_FIELD(AuraNativeRowScalars, int88_and_92);
    VIBRA_FIELD(AuraNativeRowScalars, width_left);
    VIBRA_FIELD(AuraNativeRowScalars, width_right);
    VIBRA_FIELD(derived::PleasureFactors, aggression_p7);
    VIBRA_FIELD(derived::PleasureFactors, tension_f5x);
    VIBRA_FIELD(derived::PleasureFactors, extraversion_p26);
    VIBRA_FIELD(derived::FatigueFactors, aggression_p7);
    VIBRA_FIELD(derived::FatigueFactors, self_regulation_p18);
    VIBRA_FIELD(derived::FatigueFactors, neuroticism_f9);
    VIBRA_FIELD(derived::InformationEnergy, information);
    VIBRA_FIELD(derived::InformationEnergy, energy);
    VIBRA_FIELD(EngineFrameClock, counter_frequency);
    VIBRA_FIELD(EngineFrameClock, baseline_counter_seconds);
    VIBRA_FIELD(EngineFrameClock, measured_counter_seconds);
    VIBRA_FIELD(EngineFrameClock, offset_seconds);
    VIBRA_FIELD(EngineFrameClock, previous_timestamp);
    VIBRA_FIELD(EngineFrameClock, elapsed_seconds);
    VIBRA_FIELD(F1xStatistics, sum_current);
    VIBRA_FIELD(F1xStatistics, sum_peripheral);
    VIBRA_FIELD(F1xStatistics, central_vectors);
    VIBRA_FIELD(F1xStatistics, evaluated_lanes);
    VIBRA_FIELD(F1xMappedOutputs, lut);
    VIBRA_FIELD(F1xMappedOutputs, respond_output);
    VIBRA_FIELD(F1xMappedOutputs, alive_output);
    VIBRA_FIELD(F1xRatioRing128, samples);
    VIBRA_FIELD(F1xRatioRing128, rotation);
    VIBRA_FIELD(F1xRatioRing128, primed);
    VIBRA_FIELD(FftTwiddles128, cosine);
    VIBRA_FIELD(FftTwiddles128, sine);
    VIBRA_FIELD(FrequencyHistogram256, normalized);
    VIBRA_FIELD(FrequencyHistogram256, scaled_permille);
    VIBRA_FIELD(FrameSpectrum128, normalized_magnitude);
    VIBRA_FIELD(FrameSpectrum128, tension);
    VIBRA_FIELD(FrameSpectrum128, histogram);
    VIBRA_FIELD(WeightedIndexState, value);
    VIBRA_FIELD(WeightedIndexState, final_counter);
    VIBRA_FIELD(WeightedIndexState, status);
    VIBRA_FIELD(PeriodBiquadTaps, a0);
    VIBRA_FIELD(PeriodBiquadTaps, a1);
    VIBRA_FIELD(PeriodBiquadTaps, a2);
    VIBRA_FIELD(PeriodBiquadTaps, b1);
    VIBRA_FIELD(PeriodBiquadTaps, b2);
    VIBRA_FIELD(PeriodBiquadState, x1);
    VIBRA_FIELD(PeriodBiquadState, y2);
    VIBRA_FIELD(PeriodWindowMoments, mean);
    VIBRA_FIELD(PeriodWindowMoments, stddev);
    VIBRA_FIELD(PeriodWindowMoments, valid);
    VIBRA_FIELD(PeriodPublication, f6);
    VIBRA_FIELD(PeriodPublication, f9);
    VIBRA_FIELD(PlatformCounterReading, ticks);
    VIBRA_FIELD(PlatformCounterReading, frequency_hz);
    VIBRA_FIELD(ShiftedProfileSummary, sum);
    VIBRA_FIELD(ShiftedProfileSummary, maximum);
    VIBRA_FIELD(ShiftedProfileSummary, maximum_index);
    VIBRA_FIELD(ShiftedProfileSummary, nonzero_count);
    VIBRA_FIELD(SpectrumTension, f5x);
    VIBRA_FIELD(SpectrumTension, high_to_low_ratio);

    std::cout << "enumerator\tderived::FatigueState::Attention\t"
              << static_cast<int>(derived::FatigueState::Attention) << '\n'
              << "enumerator\tderived::FatigueState::Fatigue\t"
              << static_cast<int>(derived::FatigueState::Fatigue) << '\n'
              << "enumerator\tderived::FatigueState::Healthy\t"
              << static_cast<int>(derived::FatigueState::Healthy) << '\n'
              << "enumerator\tderived::FatigueState::Excellent\t"
              << static_cast<int>(derived::FatigueState::Excellent) << '\n';
    const WeightedIndexStateStatus states[] = {
        WeightedIndexStateStatus::ok,
        WeightedIndexStateStatus::unsupported_counter,
        WeightedIndexStateStatus::invalid_count,
        WeightedIndexStateStatus::null_values,
        WeightedIndexStateStatus::invalid_initial,
        WeightedIndexStateStatus::unsafe_intermediate_position,
        WeightedIndexStateStatus::division_overflow,
    };
    const char* names[] = {"ok", "unsupported_counter", "invalid_count",
                          "null_values", "invalid_initial",
                          "unsafe_intermediate_position", "division_overflow"};
    for (std::size_t i = 0; i < sizeof(states) / sizeof(states[0]); ++i) {
        std::cout << "enumerator\tWeightedIndexStateStatus::" << names[i]
                  << '\t' << static_cast<std::int32_t>(states[i]) << '\n';
    }
}
