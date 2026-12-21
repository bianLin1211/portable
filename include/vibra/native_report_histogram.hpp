#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace vibra::portable {

// Entry producers reconstructed from ViEngine.dll RVAs 0x387030 (F) and
// 0x387430 + 0x387500 (N). These are low-level histogram transforms, not
// report-window aggregation, XML writers, or a claim that the XML captures
// one particular published snapshot.
struct NativeHistogramEntry256 {
    std::array<std::uint32_t, 256> counts{};
    float sum = 0.0f;
    float maximum = 0.0f;
    std::int32_t maximum_index = 0;
    std::uint32_t processed = 0;
};

// RVA 0x387030: add binary32 0.5f, truncate toward zero, ignore an integer
// result of zero, clamp the histogram index to [0, 255], and otherwise count
// every processed entry. base_index is added to the local maximum index.
// The supported domain is finite samples whose biased values fit the signed
// integer conversion range and whose sequential binary32 sum remains finite.
// Returns false without claiming a native result outside that domain.
bool native_histogram_f_entries(const float* samples, std::size_t count,
                                std::int32_t base_index,
                                NativeHistogramEntry256& result) noexcept;

// The native worker clears its arrays once before a frame, then invokes the
// F entry function repeatedly. This variant retains result.counts on entry
// and adds the new counts; the per-call sum, maximum, index and processed
// fields are overwritten by the new call. Rejection leaves result unchanged.
bool native_histogram_f_entries_accumulate(const float* samples, std::size_t count,
                                           std::int32_t base_index,
                                           NativeHistogramEntry256& result) noexcept;

// RVA 0x387430 converts each binary32 sample to int32 (nearest-even), then
// keeps the low 16 bits as a signed word. RVA 0x387500 clamps words above
// 255 to bin 255 and counts the rest. The native counter does not guard
// negative indices. This portable entry point therefore declines any
// negative converted word instead of reproducing an invalid memory access.
// Inputs producing nonnegative words (including the native overflow result
// whose low word is zero) are supported and validated against the DLL.
bool native_histogram_n_entries(const float* samples, std::size_t count,
                                NativeHistogramEntry256& result) noexcept;

// Accumulating form for repeated calls into one already-cleared N array.
// Only counts change; rejection leaves result unchanged.
bool native_histogram_n_entries_accumulate(const float* samples, std::size_t count,
                                           NativeHistogramEntry256& result) noexcept;

}  // namespace vibra::portable
