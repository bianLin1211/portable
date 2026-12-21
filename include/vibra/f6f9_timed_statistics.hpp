#pragma once

#include <cstddef>

namespace vibra::portable {

// One observed change of a raw F6 or F9 scalar. time_seconds is supplied by
// the caller (for example, a same-run readback timestamp); it is not sampled
// or reconstructed by this leaf.
struct F6F9TimedSample {
    double time_seconds = 0.0;
    float value = 0.0f;
};

// Half-open windows: M=(begin,end], M1=(begin,split], M2=(split,end].
struct F6F9TimeWindows {
    double begin_seconds = 0.0;
    double split_seconds = 0.0;
    double end_seconds = 0.0;
};

struct F6F9TimedTriple {
    float m = 0.0f;
    float s = 0.0f;
    float vi = 0.0f;
};

struct F6F9TimedGroup {
    F6F9TimedTriple f6;
    F6F9TimedTriple f9;
};

struct F6F9TimedStatisticsResult {
    F6F9TimedGroup m;
    F6F9TimedGroup m1;
    F6F9TimedGroup m2;
};

// Purely computational, allocation-using portable leaf. The caller supplies
// chronological raw F6 and F9 change samples after removing initial zeros and
// collapsing consecutive equal bit patterns. This function does not acquire
// those values, detect updates, or write XML.
//
// Both streams must be nonempty. Their timestamps must be finite and
// nondecreasing, values finite and strictly positive, and the requested
// windows strictly ordered finite doubles:
//     begin < split < end.
// Each of M, M1 and M2 needs at least one sample in EACH stream. Streams need
// not have the same number of samples or equal counts within a window. Times
// equal to begin are excluded; times equal to split belong to M1, not M2;
// times equal to end are included.
//
// For each group and stream, the median is the middle value for odd counts or
// the binary32 narrowing of the binary64 mean of the two middle values for
// even counts. Population standard deviation uses binary64 sequential sums,
// divides squared deviations by n (ddof=0), then narrows to binary32. Raw
// values are consumed chronologically for the mean and dispersion; only the
// median sort changes an internal copy.
//     F6.Vi = binary32(F6.S / F6.M)
//     F9.M  = min(binary32(10 * F6.S), binary32(1.0))
//     F9.S  = population sigma of raw F9
//     F9.Vi = binary32(F9.S / F9.M)
//
// This captures the aggregation relation measured in R54/R57, confirmed
// prospectively on the R58 synthetic capture, with the F9 binary32 multiply
// and saturation observed in the native special branch in R81. It is not a full upstream
// measurement algorithm, does not choose report timestamps, and is not wired
// into the production offline/live routes. Invalid input returns false and
// leaves result unchanged; allocation failure is reported as false.
bool aggregate_timestamped_f6f9(const F6F9TimedSample* f6_samples,
                                std::size_t f6_count,
                                const F6F9TimedSample* f9_samples,
                                std::size_t f9_count,
                                const F6F9TimeWindows& windows,
                                F6F9TimedStatisticsResult& result) noexcept;

}  // namespace vibra::portable
