#pragma once

#include <cstddef>

namespace vibra::portable {

// Normalized native-style statistic triple. The field names mirror the
// observed M/S/Vi elements; they are dimensionless binary32 values.
struct F6F9Triple {
    float m = 0.0f;
    float s = 0.0f;
    float vi = 0.0f;
};

struct F6F9GroupResult {
    F6F9Triple f6;
    F6F9Triple f9;
};

struct F6F9AggregationResult {
    F6F9GroupResult m;
    F6F9GroupResult m1;
    F6F9GroupResult m2;
};

// Aggregate already-computed raw F6 and F9 readings into the normalized F6/F9
// statistics observed in native M/M1/M2 rows.
//
// This is a formatting-independent, allocation-free portable leaf. It does not
// compute raw F6/F9 from pixels, parse XML, or produce any other measurement
// factor or histogram count. The caller supplies the chronological raw change
// sequences after removing the initial zero and collapsing consecutive equal
// binary32 bit patterns. This function intentionally does not poll, dedupe, or
// derive those inputs. Earlier entries are ignored; the final 14 entries of
// each sequence are aligned by position. F6 and F9 sequence lengths may differ.
//
// All inputs must be finite and strictly positive, and each sequence must have
// at least 14 entries. M uses all 14 tail entries, M1 uses the oldest four of
// that tail, and M2 uses the newest ten. For each selected group:
//   F6.M = binary32 median of raw F6; F6.S = binary32 population sigma
//   (ddof 0) of raw F6; F6.Vi = binary32(F6.S / F6.M);
//   F9.M = min(binary32(10 * F6.S), binary32(1.0)); F9.S = binary32 population sigma of raw F9;
//   F9.Vi = binary32(F9.S / F9.M).
// Sums and squared deviations accumulate in binary64. The full-window mean is
// narrowed to binary32 before each centered difference, which is itself
// narrowed to binary32 before squaring (R77 instruction-level observation).
// The median sum and multiplication by 0.5 are binary32. R81 observed the F9
// special branch reading the mapped F6 report sigma, multiplying by binary32
// 10, applying minss with binary32 1, and storing the rounded F9.M. The F9
// sigma and Vi relations were recovered from Windows vendor captures; these
// formulas do not make this leaf a general claim about every report branch. Invalid
// input returns false and leaves result unchanged.
bool aggregate_observed_f6f9(const float* raw_f6, std::size_t f6_count,
                             const float* raw_f9, std::size_t f9_count,
                             F6F9AggregationResult& result) noexcept;

}  // namespace vibra::portable
