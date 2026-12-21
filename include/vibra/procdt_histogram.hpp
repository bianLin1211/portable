#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace vibra::portable {

// Portable reconstruction of the 256-bin quantizer at native RVA
// 0x383ae0 (FUN_180383ae0), verified against the pinned ViEngine.dll.
// This is a statistics leaf only: it neither extracts a ProcDT series
// nor establishes which historical XML histogram series consumes it.
struct ProcdtHistogram256 {
    std::array<std::uint32_t, 256> counts{};
    float scale = 0.0f;
};

// Samples are the already-extracted finite measurements. +FLT_MAX and
// either signed zero are ignored. Negative samples and NaNs, when present,
// reach the quantizer and map to bin zero; +infinity can determine scale.
// Rounding assumes the process's default round-to-nearest mode, as on the
// observed native path. The caller owns all buffers and lifetime.
bool procdt_quantize_histogram(const float* samples, std::size_t count,
                               ProcdtHistogram256& result) noexcept;

// One-pass population deviation read by native ProcDT at RVA 0x3837c0.
// It omits only +FLT_MAX, accumulates in binary32 in input order, and
// returns sqrt(mean((x-mean)^2)); empty/all-omitted input yields zero.
// This verified leaf does not establish which report field consumes it.
float procdt_population_stddev(const float* samples, std::size_t count) noexcept;

}  // namespace vibra::portable
