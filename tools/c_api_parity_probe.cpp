#include "vibra/c_api.h"

#include "vibra/default_stream.hpp"
#include "vibra/frame.hpp"
#include "vibra/frame_spectrum.hpp"
#include "vibra/timed_default_stream.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>

namespace {

using vibra::portable::Bgr24Frame;
using vibra::portable::DefaultStreamAnalyzer;
using vibra::portable::DefaultStreamFrame;
using vibra::portable::FrameSpectrum128;
using vibra::portable::TimedDefaultStreamAnalyzer;

constexpr std::uint32_t kWidth = 16u;
constexpr std::uint32_t kHeight = 5u;
constexpr std::size_t kBytes =
    static_cast<std::size_t>(kWidth) * kHeight * 3u;
using Pixels = std::array<std::uint8_t, kBytes>;

int checks = 0;

bool expect(bool condition, const char* description) {
    ++checks;
    if (!condition) {
        std::cerr << "C_API_PARITY_FAIL " << description << '\n';
    }
    return condition;
}

bool same_float(float left, float right) {
    std::uint32_t a = 0u;
    std::uint32_t b = 0u;
    std::memcpy(&a, &left, sizeof a);
    std::memcpy(&b, &right, sizeof b);
    return a == b;
}

bool same_double(double left, double right) {
    std::uint64_t a = 0u;
    std::uint64_t b = 0u;
    std::memcpy(&a, &left, sizeof a);
    std::memcpy(&b, &right, sizeof b);
    return a == b;
}

Pixels make_pixels(std::uint32_t frame) {
    Pixels pixels{};
    for (std::uint32_t y = 0u; y < kHeight; ++y) {
        for (std::uint32_t x = 0u; x < kWidth; ++x) {
            std::uint32_t value = (frame + 1u) * UINT32_C(2654435761) +
                                  (y * kWidth + x + 1u) *
                                      UINT32_C(2246822519);
            for (std::uint32_t channel = 0u; channel < 3u; ++channel) {
                value = value * UINT32_C(1664525) + UINT32_C(1013904223);
                pixels[(y * kWidth + x) * 3u + channel] =
                    static_cast<std::uint8_t>(value >> 24);
            }
        }
    }
    return pixels;
}

void compare_stream(const DefaultStreamFrame& native,
                    const vibra_stream_result& facade) {
    expect(facade.struct_size == sizeof facade, "stream.struct_size");
    expect(facade.reserved0 == 0u, "stream.reserved0");
    expect(facade.frame_index == native.frame_index, "stream.frame_index");
    expect(same_float(facade.sum_current, native.f1x.sum_current),
           "stream.sum_current");
    expect(same_float(facade.sum_respond, native.f1x.sum_respond),
           "stream.sum_respond");
    expect(same_float(facade.sum_alive, native.f1x.sum_alive),
           "stream.sum_alive");
    expect(same_float(facade.sum_central, native.f1x.sum_central),
           "stream.sum_central");
    expect(same_float(facade.sum_peripheral, native.f1x.sum_peripheral),
           "stream.sum_peripheral");
    expect(facade.central_vectors == native.f1x.central_vectors,
           "stream.central_vectors");
    expect(facade.peripheral_vectors == native.f1x.peripheral_vectors,
           "stream.peripheral_vectors");
    expect(facade.respond_lanes == native.f1x.respond_lanes,
           "stream.respond_lanes");
    expect(facade.evaluated_lanes == native.f1x.evaluated_lanes,
           "stream.evaluated_lanes");
    expect(same_float(facade.f1x_ratio, native.f1x_ratio),
           "stream.f1x_ratio");
    expect(same_float(facade.f1x_delta, native.f1x_delta),
           "stream.f1x_delta");
    expect(same_float(facade.mean_current, native.mean_current),
           "stream.mean_current");
    expect(same_float(facade.mean_respond, native.mean_respond),
           "stream.mean_respond");
    expect(facade.has_period_publication ==
               (native.period_publication.has_value() ? 1u : 0u),
           "stream.has_period_publication");
    if (native.period_publication.has_value()) {
        expect(same_float(facade.period_f6, native.period_publication->f6),
               "stream.period_f6");
        expect(same_float(facade.period_f7, native.period_publication->f7),
               "stream.period_f7");
        expect(same_float(facade.period_f8, native.period_publication->f8),
               "stream.period_f8");
        expect(same_float(facade.period_f9, native.period_publication->f9),
               "stream.period_f9");
    } else {
        expect(facade.period_f6 == 0.0f && facade.period_f7 == 0.0f &&
                   facade.period_f8 == 0.0f && facade.period_f9 == 0.0f,
               "stream.absent_period_fields_zero");
    }
    expect(facade.f1x_history_releases ==
               static_cast<std::uint64_t>(native.f1x_history_releases),
           "stream.f1x_history_releases");
}

void compare_spectrum(const FrameSpectrum128& native,
                      const vibra_spectrum_result& facade) {
    expect(facade.struct_size == sizeof facade, "spectrum.struct_size");
    for (std::size_t i = 0u; i < 64u; ++i) {
        expect(same_float(facade.normalized_magnitude[i],
                          native.normalized_magnitude[i]),
               "spectrum.normalized_magnitude");
    }
    expect(same_float(facade.f5x, native.tension.f5x), "spectrum.f5x");
    expect(same_float(facade.high_to_low_ratio,
                      native.tension.high_to_low_ratio),
           "spectrum.high_to_low_ratio");
    for (std::size_t i = 0u; i < 256u; ++i) {
        expect(same_float(facade.histogram_normalized[i],
                          native.histogram.normalized[i]),
               "spectrum.histogram_normalized");
        expect(facade.histogram_permille[i] ==
                   native.histogram.scaled_permille[i],
               "spectrum.histogram_permille");
    }
}

void compare_clock(const vibra::portable::EngineFrameClock& native,
                   const vibra_clock_state& facade) {
    expect(facade.struct_size == sizeof facade, "clock.struct_size");
    expect(same_double(facade.counter_frequency, native.counter_frequency),
           "clock.counter_frequency");
    expect(same_double(facade.baseline_counter_seconds,
                       native.baseline_counter_seconds),
           "clock.baseline_counter_seconds");
    expect(same_double(facade.measured_counter_seconds,
                       native.measured_counter_seconds),
           "clock.measured_counter_seconds");
    expect(same_double(facade.offset_seconds, native.offset_seconds),
           "clock.offset_seconds");
    expect(same_double(facade.previous_timestamp, native.previous_timestamp),
           "clock.previous_timestamp");
    expect(same_double(facade.elapsed_seconds, native.elapsed_seconds),
           "clock.elapsed_seconds");
}

int probe_default_stream() {
    DefaultStreamAnalyzer reference(kWidth, kHeight);
    vibra_c_default_stream* stream = nullptr;
    if (!expect(vibra_c_default_stream_create(kWidth, kHeight, &stream) ==
                        VIBRA_C_OK &&
                    stream != nullptr,
                "default.create")) {
        return 1;
    }
    vibra_spectrum_result spectrum{};
    spectrum.struct_size = static_cast<std::uint32_t>(sizeof spectrum);
    spectrum.f5x = 123.0f;
    FrameSpectrum128 direct_spectrum{};
    if (!expect(vibra_c_default_stream_spectrum(stream, &spectrum) ==
                        VIBRA_C_NOT_READY &&
                    !reference.analyze_spectrum(direct_spectrum) &&
                    spectrum.f5x == 123.0f,
                "default.not_ready_is_atomic")) {
        return 1;
    }

    vibra_stream_result result{};
    result.struct_size = static_cast<std::uint32_t>(sizeof result);
    std::uint32_t publications = 0u;
    double last_timestamp = 0.0;
    for (std::uint32_t index = 0u; index < 32u; ++index) {
        const Pixels pixels = make_pixels(index);
        const auto frame = Bgr24Frame::copy(pixels.data(), pixels.size(),
                                            kWidth, kHeight);
        if (!expect(frame.has_value(), "default.frame_copy")) {
            return 1;
        }
        last_timestamp = static_cast<double>(index + 1u) * 0.04;
        const auto expected = reference.push(*frame, last_timestamp);
        if (!expect(expected.has_value(), "default.direct_accept")) {
            return 1;
        }
        const std::uint32_t status = vibra_c_default_stream_push(
            stream, pixels.data(), pixels.size(), last_timestamp, &result);
        if (!expect(status == VIBRA_C_OK, "default.c_accept")) {
            return 1;
        }
        compare_stream(*expected, result);
        if (expected->period_publication.has_value()) {
            ++publications;
        }
    }
    const vibra_stream_result before = result;
    const std::uint64_t count_before = reference.frame_count();
    expect(vibra_c_default_stream_push(
               stream, make_pixels(0u).data(), kBytes, last_timestamp,
               &result) == VIBRA_C_REJECTED_TIMESTAMP,
           "default.repeated_timestamp_rejected");
    expect(std::memcmp(&before, &result, sizeof result) == 0,
           "default.rejected_result_unchanged");
    expect(reference.frame_count() == count_before,
           "default.direct_count_after_rejection");
    std::uint64_t count = 0u;
    expect(vibra_c_default_stream_frame_count(stream, &count) == VIBRA_C_OK &&
               count == count_before,
           "default.count_after_rejection");

    if (!expect(reference.analyze_spectrum(direct_spectrum),
                "default.direct_spectrum")) {
        return 1;
    }
    if (!expect(vibra_c_default_stream_spectrum(stream, &spectrum) ==
                    VIBRA_C_OK,
                "default.c_spectrum")) {
        return 1;
    }
    compare_spectrum(direct_spectrum, spectrum);

    vibra_c_default_stream* cloned = nullptr;
    if (!expect(vibra_c_default_stream_clone(stream, &cloned) == VIBRA_C_OK &&
                    cloned != nullptr,
                "default.clone")) {
        return 1;
    }
    DefaultStreamAnalyzer reference_clone(reference);
    const Pixels extra = make_pixels(32u);
    const auto extra_frame = Bgr24Frame::copy(extra.data(), extra.size(),
                                               kWidth, kHeight);
    if (!expect(extra_frame.has_value(), "default.clone_frame")) {
        return 1;
    }
    const auto clone_expected = reference_clone.push(*extra_frame, 2.0);
    if (!expect(clone_expected.has_value(), "default.clone_direct") ||
        !expect(vibra_c_default_stream_push(cloned, extra.data(),
                                             extra.size(), 2.0,
                                             &result) == VIBRA_C_OK,
                "default.clone_push")) {
        return 1;
    }
    compare_stream(*clone_expected, result);
    expect(vibra_c_default_stream_frame_count(cloned, &count) == VIBRA_C_OK &&
               count == count_before + 1u,
           "default.clone_count");
    expect(vibra_c_default_stream_frame_count(stream, &count) == VIBRA_C_OK &&
               count == count_before,
           "default.original_count_unchanged");
    expect(vibra_c_default_stream_destroy(cloned) == VIBRA_C_OK,
           "default.clone_destroy");

    expect(vibra_c_default_stream_reset(stream) == VIBRA_C_OK,
           "default.reset");
    reference.reset();
    expect(vibra_c_default_stream_frame_count(stream, &count) == VIBRA_C_OK &&
               count == 0u && reference.frame_count() == 0u,
           "default.reset_counts");
    expect(vibra_c_default_stream_spectrum(stream, &spectrum) ==
               VIBRA_C_NOT_READY,
           "default.reset_spectrum_not_ready");
    const Pixels reused = make_pixels(0u);
    const auto reused_frame = Bgr24Frame::copy(reused.data(), reused.size(),
                                                kWidth, kHeight);
    if (!expect(reused_frame.has_value(), "default.reuse_frame")) {
        return 1;
    }
    const auto reused_expected = reference.push(*reused_frame, 0.04);
    if (!expect(reused_expected.has_value(), "default.reuse_direct") ||
        !expect(vibra_c_default_stream_push(stream, reused.data(),
                                             reused.size(), 0.04,
                                             &result) == VIBRA_C_OK,
                "default.reuse_push")) {
        return 1;
    }
    compare_stream(*reused_expected, result);
    expect(vibra_c_default_stream_destroy(stream) == VIBRA_C_OK,
           "default.destroy");
    return publications == 0u ? 2 : 0;
}

int probe_timed_stream() {
    TimedDefaultStreamAnalyzer reference(kWidth, kHeight, 1000000000.0, 0.0);
    vibra_c_timed_stream* stream = nullptr;
    if (!expect(vibra_c_timed_stream_create(
                    kWidth, kHeight, 1000000000.0, 0.0, &stream) ==
                        VIBRA_C_OK &&
                    stream != nullptr,
                "timed.create")) {
        return 1;
    }
    expect(reference.start_engine(1000, 0.5),
           "timed.direct_start_engine");
    expect(vibra_c_timed_stream_start_engine(stream, 1000, 0.5) ==
               VIBRA_C_OK,
           "timed.c_start_engine");
    vibra_clock_state clock{};
    clock.struct_size = static_cast<std::uint32_t>(sizeof clock);
    expect(vibra_c_timed_stream_get_clock(stream, &clock) == VIBRA_C_OK,
           "timed.c_initial_clock");
    compare_clock(reference.clock_state(), clock);

    vibra_stream_result result{};
    result.struct_size = static_cast<std::uint32_t>(sizeof result);
    for (std::uint32_t index = 0u; index < 32u; ++index) {
        const Pixels pixels = make_pixels(index);
        const auto frame = Bgr24Frame::copy(pixels.data(), pixels.size(),
                                            kWidth, kHeight);
        if (!expect(frame.has_value(), "timed.frame_copy")) {
            return 1;
        }
        const std::int64_t ticks =
            41000000 + static_cast<std::int64_t>(index) * 40000000;
        const double timestamp =
            0.54 + static_cast<double>(index) * 0.04;
        const auto expected = reference.push(*frame, ticks, timestamp);
        if (!expect(expected.has_value(), "timed.direct_accept") ||
            !expect(vibra_c_timed_stream_push(
                        stream, pixels.data(), pixels.size(), ticks,
                        timestamp, &result) == VIBRA_C_OK,
                    "timed.c_accept")) {
            return 1;
        }
        compare_stream(*expected, result);
    }
    expect(vibra_c_timed_stream_get_clock(stream, &clock) == VIBRA_C_OK,
           "timed.c_clock_after_frames");
    compare_clock(reference.clock_state(), clock);

    const vibra_stream_result before = result;
    const vibra_clock_state clock_before = clock;
    const Pixels rewind_pixels = make_pixels(32u);
    const auto rewind_frame = Bgr24Frame::copy(
        rewind_pixels.data(), rewind_pixels.size(), kWidth, kHeight);
    if (!expect(rewind_frame.has_value(), "timed.rewind_frame") ||
        !expect(!reference.push(*rewind_frame, 1321000000, 0.1).has_value(),
                "timed.direct_rewind_rejected") ||
        !expect(vibra_c_timed_stream_push(
                    stream, rewind_pixels.data(), rewind_pixels.size(),
                    1321000000, 0.1, &result) ==
                    VIBRA_C_REJECTED_TIMESTAMP,
                "timed.c_rewind_rejected")) {
        return 1;
    }
    expect(std::memcmp(&before, &result, sizeof result) == 0,
           "timed.rejected_result_unchanged");
    expect(vibra_c_timed_stream_start_engine(stream, 2000, 0.5) ==
               VIBRA_C_REJECTED_TIMESTAMP,
           "timed.c_reseed_rejected");
    expect(vibra_c_timed_stream_get_clock(stream, &clock) == VIBRA_C_OK &&
               std::memcmp(&clock_before, &clock, sizeof clock) == 0,
           "timed.clock_unchanged_after_rejections");
    compare_clock(reference.clock_state(), clock);

    vibra_spectrum_result spectrum{};
    spectrum.struct_size = static_cast<std::uint32_t>(sizeof spectrum);
    FrameSpectrum128 direct_spectrum{};
    if (!expect(reference.analyze_spectrum(direct_spectrum),
                "timed.direct_spectrum") ||
        !expect(vibra_c_timed_stream_spectrum(stream, &spectrum) ==
                    VIBRA_C_OK,
                "timed.c_spectrum")) {
        return 1;
    }
    compare_spectrum(direct_spectrum, spectrum);

    vibra_c_timed_stream* cloned = nullptr;
    if (!expect(vibra_c_timed_stream_clone(stream, &cloned) == VIBRA_C_OK &&
                    cloned != nullptr,
                "timed.clone")) {
        return 1;
    }
    TimedDefaultStreamAnalyzer reference_clone(reference);
    const Pixels extra = make_pixels(33u);
    const auto extra_frame = Bgr24Frame::copy(extra.data(), extra.size(),
                                               kWidth, kHeight);
    if (!expect(extra_frame.has_value(), "timed.clone_frame")) {
        return 1;
    }
    const auto clone_expected =
        reference_clone.push(*extra_frame, 1701000000, 1.86);
    if (!expect(clone_expected.has_value(), "timed.clone_direct") ||
        !expect(vibra_c_timed_stream_push(
                    cloned, extra.data(), extra.size(), 1701000000, 1.86,
                    &result) == VIBRA_C_OK,
                "timed.clone_push")) {
        return 1;
    }
    compare_stream(*clone_expected, result);
    std::uint64_t count = 0u;
    expect(vibra_c_timed_stream_frame_count(cloned, &count) == VIBRA_C_OK &&
               count == 33u,
           "timed.clone_count");
    expect(vibra_c_timed_stream_frame_count(stream, &count) == VIBRA_C_OK &&
               count == 32u,
           "timed.original_count_unchanged");
    expect(vibra_c_timed_stream_destroy(cloned) == VIBRA_C_OK,
           "timed.clone_destroy");

    expect(vibra_c_timed_stream_reset(stream) == VIBRA_C_OK,
           "timed.reset");
    reference.reset();
    expect(vibra_c_timed_stream_frame_count(stream, &count) == VIBRA_C_OK &&
               count == 0u && reference.frame_count() == 0u,
           "timed.reset_counts");
    expect(vibra_c_timed_stream_get_clock(stream, &clock) == VIBRA_C_OK &&
               std::memcmp(&clock_before, &clock, sizeof clock) == 0,
           "timed.clock_retained_by_reset");
    compare_clock(reference.clock_state(), clock);
    expect(vibra_c_timed_stream_spectrum(stream, &spectrum) ==
               VIBRA_C_NOT_READY,
           "timed.reset_spectrum_not_ready");
    const auto reused_expected =
        reference.push(*extra_frame, 1781000000, 1.90);
    if (!expect(reused_expected.has_value(), "timed.reuse_direct") ||
        !expect(vibra_c_timed_stream_push(
                    stream, extra.data(), extra.size(), 1781000000, 1.90,
                    &result) == VIBRA_C_OK,
                "timed.reuse_push")) {
        return 1;
    }
    compare_stream(*reused_expected, result);
    expect(vibra_c_timed_stream_get_clock(stream, &clock) == VIBRA_C_OK,
           "timed.c_clock_after_reuse");
    compare_clock(reference.clock_state(), clock);
    expect(vibra_c_timed_stream_destroy(stream) == VIBRA_C_OK,
           "timed.destroy");

    vibra_c_timed_stream* invalid =
        reinterpret_cast<vibra_c_timed_stream*>(static_cast<std::uintptr_t>(1));
    expect(vibra_c_timed_stream_create(kWidth, kHeight, 0.0, 0.0,
                                       &invalid) ==
               VIBRA_C_INVALID_ARGUMENT &&
               invalid == nullptr,
           "timed.invalid_clock_configuration");
    invalid = reinterpret_cast<vibra_c_timed_stream*>(
        static_cast<std::uintptr_t>(1));
    expect(vibra_c_timed_stream_create(kWidth, kHeight,
                                       std::numeric_limits<double>::quiet_NaN(),
                                       0.0, &invalid) ==
               VIBRA_C_INVALID_ARGUMENT &&
               invalid == nullptr,
           "timed.nan_clock_configuration");
    return 0;
}

int probe_standalone_and_inventory() {
    std::array<float, 128> samples{};
    for (std::size_t i = 0u; i < samples.size(); ++i) {
        samples[i] = static_cast<float>(
            std::sin(static_cast<double>(i) * 0.17) + 0.2);
    }
    FrameSpectrum128 native{};
    vibra_spectrum_result facade{};
    facade.struct_size = static_cast<std::uint32_t>(sizeof facade);
    if (!expect(vibra::portable::analyze_frame_spectrum_128(
                    samples.data(), 43, native),
                "standalone.direct") ||
        !expect(vibra_c_frame_spectrum_analyze(samples.data(), 43, &facade) ==
                    VIBRA_C_OK,
                "standalone.c") ||
        !expect(vibra_c_frame_spectrum_analyze(samples.data(), -171, &facade) ==
                    VIBRA_C_OK,
                "standalone.negative_rotation")) {
        return 1;
    }
    FrameSpectrum128 negative_rotation{};
    expect(vibra::portable::analyze_frame_spectrum_128(
               samples.data(), -171, negative_rotation),
           "standalone.negative_direct");
    compare_spectrum(negative_rotation, facade);

    expect(vibra_c_abi_version() == VIBRA_C_ABI_VERSION,
           "inventory.abi_version");
    expect(vibra_c_native_export_count() == 42u,
           "inventory.export_count");
    expect(std::strcmp(vibra_c_native_export_symbol(1u),
                       "??0CViEngineExAPI@@QEAA@AEBV0@@Z") == 0,
           "inventory.first_symbol");
    expect(std::strcmp(vibra_c_native_export_symbol(42u),
                       "?menuStatus@CViEngineExAPI@@UEAAXPEB_WAEAH1@Z") == 0,
           "inventory.last_symbol");
    for (std::uint32_t ordinal = 1u; ordinal <= 42u; ++ordinal) {
        void* function =
            reinterpret_cast<void*>(static_cast<std::uintptr_t>(1));
        expect(vibra_c_native_export_symbol(ordinal) != nullptr,
               "inventory.symbol_present");
        expect(vibra_c_native_export_status(ordinal) == VIBRA_C_UNSUPPORTED,
               "inventory.status_unsupported");
        expect(vibra_c_native_export_resolve(ordinal, &function) ==
                   VIBRA_C_UNSUPPORTED &&
                   function == nullptr,
               "inventory.resolve_unsupported");
    }
    expect(vibra_c_native_export_symbol(0u) == nullptr &&
               vibra_c_native_export_symbol(43u) == nullptr,
           "inventory.symbol_out_of_range");
    expect(vibra_c_native_export_status(0u) == VIBRA_C_INVALID_ARGUMENT &&
               vibra_c_native_export_status(43u) == VIBRA_C_INVALID_ARGUMENT,
           "inventory.status_out_of_range");
    expect(vibra_c_native_export_resolve(1u, nullptr) ==
               VIBRA_C_INVALID_ARGUMENT,
           "inventory.null_resolve_output");
    return 0;
}

} // namespace

int main() {
    const int default_status = probe_default_stream();
    const int timed_status = probe_timed_stream();
    const int standalone_status = probe_standalone_and_inventory();
    if (default_status != 0 || timed_status != 0 || standalone_status != 0) {
        std::cerr << "C_API_PARITY_FAIL checks=" << checks
                  << " default=" << default_status
                  << " timed=" << timed_status
                  << " standalone=" << standalone_status << '\n';
        return 1;
    }
    std::cout << "C_API_PARITY_OK version=1 checks=" << checks
              << " stream_frames=32 timed_frames=32 spectrum_matches=2"
              << " native_exports=42\n";
    return 0;
}
