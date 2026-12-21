// Concurrency evidence for the checked portable API surface.  This test does
// not load ViEngine.dll and does not claim that one mutable instance may be
// accessed concurrently without external synchronization.
#include "vibra/default_stream.hpp"
#include "vibra/f1x_ring.hpp"
#include "vibra/frame.hpp"
#include "vibra/frame_spectrum.hpp"
#include "vibra/period_stats.hpp"
#include "vibra/timed_default_stream.hpp"

#include <array>
#include <atomic>
#include <cfloat>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace {

namespace vp = vibra::portable;

constexpr std::size_t kSharedWorkers = 8u;
constexpr std::size_t kSharedRounds = 48u;
constexpr std::size_t kSpectrumRotations = 6u;
constexpr std::size_t kStreamWorkers = 8u;
constexpr std::size_t kStreamRepeats = 3u;
constexpr std::size_t kStreamFrames = 12u;
constexpr std::size_t kTimedWorkers = 4u;
constexpr std::size_t kTimedRepeats = 2u;
constexpr std::size_t kBankWorkers = 8u;
constexpr std::size_t kBankRepeats = 2u;
constexpr std::size_t kBankSteps = 400u;

struct StartGate {
    std::atomic<unsigned> ready{0};
    std::atomic<bool> go{false};
};

void await_start(StartGate& gate) {
    gate.ready.fetch_add(1u, std::memory_order_acq_rel);
    while (!gate.go.load(std::memory_order_acquire)) {
        std::this_thread::yield();
    }
}

void release_start(StartGate& gate, std::size_t workers) {
    while (gate.ready.load(std::memory_order_acquire) <
           static_cast<unsigned>(workers)) {
        std::this_thread::yield();
    }
    gate.go.store(true, std::memory_order_release);
}

bool same_f32(float a, float b) noexcept {
    std::uint32_t ua = 0;
    std::uint32_t ub = 0;
    static_assert(sizeof(a) == sizeof(ua), "binary32 size changed");
    std::memcpy(&ua, &a, sizeof(ua));
    std::memcpy(&ub, &b, sizeof(ub));
    return ua == ub;
}

bool same_f64(double a, double b) noexcept {
    std::uint64_t ua = 0;
    std::uint64_t ub = 0;
    std::memcpy(&ua, &a, sizeof(ua));
    std::memcpy(&ub, &b, sizeof(ub));
    return ua == ub;
}

std::uint32_t next_u32(std::uint32_t& state) noexcept {
    state ^= state << 13u;
    state ^= state >> 17u;
    state ^= state << 5u;
    return state;
}

struct StreamCase {
    std::uint32_t width;
    std::uint32_t height;
    std::uint32_t seed;
    vp::PeriodBiquadTaps taps;
    double counter_frequency;
    double baseline_counter_seconds;
    std::int64_t startup_ticks;
    std::int64_t tick_step;
};

vp::PeriodBiquadTaps alternate_taps() noexcept {
    vp::PeriodBiquadTaps taps{};
    taps.a0 = 0.375f;
    taps.a1 = -0.25f;
    taps.a2 = 0.125f;
    taps.b1 = -0.5f;
    taps.b2 = 0.0625f;
    return taps;
}

std::vector<StreamCase> make_cases() {
    return {
        {16u, 5u, 0xA11CE001u, vp::DefaultStreamAnalyzer::observed_period_taps(),
         512.0, 0.25, 128, 16},
        {24u, 5u, 0xBEEF0002u, alternate_taps(), 1024.0, 0.125, 256, 32},
        {32u, 8u, 0xC0FFEE03u, vp::DefaultStreamAnalyzer::observed_period_taps(),
         2048.0, 0.5, 1024, 64},
        {40u, 6u, 0xD15EA504u, alternate_taps(), 4096.0, 0.25, 2048, 128},
    };
}

vp::Bgr24Frame make_frame(const StreamCase& c, std::size_t frame_index,
                          std::uint32_t variant) {
    const std::size_t pixels =
        static_cast<std::size_t>(c.width) * static_cast<std::size_t>(c.height);
    std::vector<std::uint8_t> bytes(pixels * 3u);
    std::uint32_t state =
        c.seed ^ ((variant + 1u) * 0x9E3779B9u) ^
        ((static_cast<std::uint32_t>(frame_index) + 1u) * 0x85EBCA6Bu);
    if (state == 0u) state = 0xA5A5A501u;
    for (std::size_t pixel = 0; pixel < pixels; ++pixel) {
        const std::uint32_t a = next_u32(state);
        const std::uint32_t b = next_u32(state);
        const std::size_t at = pixel * 3u;
        bytes[at] = static_cast<std::uint8_t>(a >> 24u);
        bytes[at + 1u] = static_cast<std::uint8_t>(a >> 8u);
        bytes[at + 2u] = static_cast<std::uint8_t>(b >> 16u);
    }
    const auto frame = vp::Bgr24Frame::copy(
        bytes.data(), bytes.size(), c.width, c.height);
    if (!frame) throw std::runtime_error("in test input frame creation failed");
    return *frame;
}

struct BasicResult {
    std::size_t operations = 0;
    std::size_t mismatches = 0;
};

bool same_f1x(const vp::F1xStatistics& a, const vp::F1xStatistics& b) noexcept {
    return same_f32(a.sum_current, b.sum_current) &&
           same_f32(a.sum_respond, b.sum_respond) &&
           same_f32(a.sum_alive, b.sum_alive) &&
           same_f32(a.sum_central, b.sum_central) &&
           same_f32(a.sum_peripheral, b.sum_peripheral) &&
           a.central_vectors == b.central_vectors &&
           a.peripheral_vectors == b.peripheral_vectors &&
           a.respond_lanes == b.respond_lanes &&
           a.evaluated_lanes == b.evaluated_lanes;
}

bool same_publication(const vp::PeriodPublication& a,
                      const vp::PeriodPublication& b) noexcept {
    return same_f32(a.f6, b.f6) && same_f32(a.f7, b.f7) &&
           same_f32(a.f8, b.f8) && same_f32(a.f9, b.f9);
}

bool same_default_frame(const vp::DefaultStreamFrame& a,
                        const vp::DefaultStreamFrame& b) noexcept {
    if (a.frame_index != b.frame_index || !same_f1x(a.f1x, b.f1x) ||
        !same_f32(a.f1x_ratio, b.f1x_ratio) ||
        !same_f32(a.f1x_delta, b.f1x_delta) ||
        !same_f32(a.mean_current, b.mean_current) ||
        !same_f32(a.mean_respond, b.mean_respond) ||
        a.f1x_history_releases != b.f1x_history_releases ||
        a.period_publication.has_value() != b.period_publication.has_value()) {
        return false;
    }
    return !a.period_publication ||
           same_publication(*a.period_publication, *b.period_publication);
}

bool same_history(const vp::F1xRatioRing128& a,
                  const vp::F1xRatioRing128& b) noexcept {
    if (a.rotation != b.rotation || a.primed != b.primed) return false;
    for (std::size_t i = 0; i < a.samples.size(); ++i) {
        if (!same_f32(a.samples[i], b.samples[i])) return false;
    }
    return true;
}

bool same_bank(const vp::PeriodStatBank100& a,
               const vp::PeriodStatBank100& b) noexcept {
    for (std::size_t i = 0; i < vp::PeriodStatBank100::capacity; ++i) {
        if (!same_f32(a.first_values()[i], b.first_values()[i]) ||
            !same_f32(a.second_values()[i], b.second_values()[i])) {
            return false;
        }
    }
    return a.next_index() == b.next_index() &&
           a.total_writes() == b.total_writes() &&
           a.valid_count() == b.valid_count() &&
           same_f32(a.shared_sum(), b.shared_sum());
}

bool same_period_state(const vp::PeriodTrackerState& a,
                       const vp::PeriodTrackerState& b) noexcept {
    return same_f32(a.filter.x1, b.filter.x1) &&
           same_f32(a.filter.x2, b.filter.x2) &&
           same_f32(a.filter.y1, b.filter.y1) &&
           same_f32(a.filter.y2, b.filter.y2) &&
           same_bank(a.bank, b.bank) &&
           same_f32(a.last_filtered, b.last_filtered) &&
           same_f64(a.previous_zero_time, b.previous_zero_time) &&
           same_f64(a.previous_sample_time, b.previous_sample_time);
}

bool same_spectrum(const vp::FrameSpectrum128& a,
                   const vp::FrameSpectrum128& b) noexcept {
    for (std::size_t i = 0; i < vp::kFrameSpectrumBins; ++i) {
        if (!same_f32(a.normalized_magnitude[i], b.normalized_magnitude[i])) {
            return false;
        }
    }
    if (!same_f32(a.tension.f5x, b.tension.f5x) ||
        !same_f32(a.tension.high_to_low_ratio, b.tension.high_to_low_ratio)) {
        return false;
    }
    for (std::size_t i = 0; i < vp::kFrequencyHistogramBins; ++i) {
        if (!same_f32(a.histogram.normalized[i], b.histogram.normalized[i]) ||
            a.histogram.scaled_permille[i] != b.histogram.scaled_permille[i]) {
            return false;
        }
    }
    return true;
}

struct StreamTrace {
    bool ok = true;
    std::vector<vp::DefaultStreamFrame> frames;
    bool spectrum_ready = false;
    vp::FrameSpectrum128 spectrum{};
    vp::F1xRatioRing128 history{};
    vp::PeriodTrackerState period{};
    vp::PeriodPublication last_period{};
};

StreamTrace run_stream(const StreamCase& c, std::uint32_t variant) {
    StreamTrace trace;
    vp::DefaultStreamAnalyzer analyzer(c.width, c.height, c.taps);
    trace.frames.reserve(kStreamFrames);
    for (std::size_t i = 0; i < kStreamFrames; ++i) {
        const auto frame = make_frame(c, i, variant);
        const double timestamp =
            0.125 + static_cast<double>(i) * 0.03125;
        const auto result = analyzer.push(frame, timestamp);
        if (!result) {
            trace.ok = false;
            return trace;
        }
        trace.frames.push_back(*result);
    }
    trace.spectrum_ready = analyzer.analyze_spectrum(trace.spectrum);
    trace.history = analyzer.fft_history();
    trace.period = analyzer.period_state();
    trace.last_period = analyzer.last_period_publication();
    return trace;
}

bool same_stream_trace(const StreamTrace& a, const StreamTrace& b) noexcept {
    if (!a.ok || !b.ok || a.frames.size() != b.frames.size() ||
        a.spectrum_ready != b.spectrum_ready ||
        !same_history(a.history, b.history) ||
        !same_period_state(a.period, b.period) ||
        !same_publication(a.last_period, b.last_period) ||
        !same_spectrum(a.spectrum, b.spectrum)) {
        return false;
    }
    for (std::size_t i = 0; i < a.frames.size(); ++i) {
        if (!same_default_frame(a.frames[i], b.frames[i])) return false;
    }
    return true;
}

bool same_clock(const vp::EngineFrameClock& a,
                const vp::EngineFrameClock& b) noexcept {
    return same_f64(a.counter_frequency, b.counter_frequency) &&
           same_f64(a.baseline_counter_seconds, b.baseline_counter_seconds) &&
           same_f64(a.measured_counter_seconds, b.measured_counter_seconds) &&
           same_f64(a.offset_seconds, b.offset_seconds) &&
           same_f64(a.previous_timestamp, b.previous_timestamp) &&
           same_f64(a.elapsed_seconds, b.elapsed_seconds);
}

struct TimedTrace {
    bool ok = true;
    std::vector<vp::DefaultStreamFrame> frames;
    vp::EngineFrameClock clock{};
    vp::F1xRatioRing128 history{};
    vp::PeriodTrackerState period{};
    vp::PeriodPublication last_period{};
    bool spectrum_ready = false;
    vp::FrameSpectrum128 spectrum{};
};

TimedTrace run_timed(const StreamCase& c, std::uint32_t variant) {
    TimedTrace trace;
    vp::TimedDefaultStreamAnalyzer analyzer(
        c.width, c.height, c.counter_frequency, c.baseline_counter_seconds,
        c.taps);
    if (!analyzer.start_engine(c.startup_ticks, 0.0)) {
        trace.ok = false;
        return trace;
    }
    trace.frames.reserve(kStreamFrames);
    for (std::size_t i = 0; i < kStreamFrames; ++i) {
        const auto frame = make_frame(c, i, variant);
        const std::int64_t ticks =
            c.startup_ticks +
            static_cast<std::int64_t>(i) * c.tick_step;
        const double timestamp =
            0.0625 + static_cast<double>(i) * 0.015625;
        const auto result = analyzer.push(frame, ticks, timestamp);
        if (!result) {
            trace.ok = false;
            return trace;
        }
        trace.frames.push_back(*result);
    }
    trace.clock = analyzer.clock_state();
    trace.history = analyzer.stream().fft_history();
    trace.period = analyzer.stream().period_state();
    trace.last_period = analyzer.stream().last_period_publication();
    trace.spectrum_ready = analyzer.analyze_spectrum(trace.spectrum);
    return trace;
}

bool same_timed_trace(const TimedTrace& a, const TimedTrace& b) noexcept {
    if (!a.ok || !b.ok || a.frames.size() != b.frames.size() ||
        !same_clock(a.clock, b.clock) ||
        !same_history(a.history, b.history) ||
        !same_period_state(a.period, b.period) ||
        !same_publication(a.last_period, b.last_period) ||
        a.spectrum_ready != b.spectrum_ready ||
        !same_spectrum(a.spectrum, b.spectrum)) {
        return false;
    }
    for (std::size_t i = 0; i < a.frames.size(); ++i) {
        if (!same_default_frame(a.frames[i], b.frames[i])) return false;
    }
    return true;
}

float bank_value(std::uint32_t variant, std::size_t step) noexcept {
    if (step % 37u == 36u) return FLT_MAX;
    std::uint32_t state =
        0xC001D00Du ^ ((variant + 1u) * 0x9E3779B9u) ^
        (static_cast<std::uint32_t>(step + 1u) * 0x85EBCA6Bu);
    if (state == 0u) state = 0x13579BDFu;
    const std::uint32_t mixed = next_u32(state);
    return -50.0f + static_cast<float>(mixed >> 16u) * (1.0f / 256.0f);
}

struct BankTrace {
    std::vector<float> first_returns;
    std::vector<float> second_returns;
    vp::PeriodStatBank100 bank;
};

BankTrace run_bank(std::uint32_t variant) {
    BankTrace trace;
    trace.first_returns.reserve(kBankSteps);
    trace.second_returns.reserve(kBankSteps);
    for (std::size_t i = 0; i < kBankSteps; ++i) {
        const float value = bank_value(variant, i);
        trace.first_returns.push_back(trace.bank.insert_first(value));
        trace.second_returns.push_back(trace.bank.insert_second(value));
    }
    return trace;
}

bool same_bank_trace(const BankTrace& a, const BankTrace& b) noexcept {
    if (a.first_returns.size() != b.first_returns.size() ||
        a.second_returns.size() != b.second_returns.size() ||
        !same_bank(a.bank, b.bank)) {
        return false;
    }
    for (std::size_t i = 0; i < a.first_returns.size(); ++i) {
        if (!same_f32(a.first_returns[i], b.first_returns[i]) ||
            !same_f32(a.second_returns[i], b.second_returns[i])) {
            return false;
        }
    }
    return true;
}

int run_checks() {
    const auto cases = make_cases();
    const StreamCase shared_case = cases[2];
    const vp::Bgr24Frame shared_frame = make_frame(shared_case, 0u, 77u);
    const std::size_t shared_pixels =
        static_cast<std::size_t>(shared_frame.width()) *
        static_cast<std::size_t>(shared_frame.height());
    std::vector<std::uint8_t> shared_mask(shared_pixels);
    std::uint32_t mask_state = 0x7E57DA7Au;
    for (std::size_t i = 0; i < shared_mask.size(); ++i) {
        shared_mask[i] = static_cast<std::uint8_t>(next_u32(mask_state) >> 24u);
    }
    std::array<float, vp::kFrameSpectrumLength> shared_samples{};
    for (std::size_t i = 0; i < shared_samples.size(); ++i) {
        const std::uint32_t x =
            static_cast<std::uint32_t>((i * 37u + 11u) % 257u);
        shared_samples[i] =
            static_cast<float>(x) * (1.0f / 256.0f) - 0.5f;
    }
    const std::array<std::ptrdiff_t, kSpectrumRotations> rotations{
        0, 1, 7, 43, 59, 127};

    const auto expected_mono = vp::mono8_from_bgr24(shared_frame);
    const auto expected_f32 = vp::mono_f32_from_bgr24(shared_frame);
    const auto expected_masked = vp::mono8_masked_from_bgr24(
        shared_frame, shared_mask.data(), shared_mask.size());
    if (!expected_masked) throw std::runtime_error("masked baseline failed");
    std::array<vp::FrameSpectrum128, kSpectrumRotations>
        expected_spectra{};
    for (std::size_t i = 0; i < rotations.size(); ++i) {
        if (!vp::analyze_frame_spectrum_128(
                shared_samples.data(), rotations[i], expected_spectra[i])) {
            throw std::runtime_error("spectrum baseline failed");
        }
    }
    const std::vector<std::uint8_t> original_frame(
        shared_frame.data(), shared_frame.data() + shared_frame.byte_count());
    const std::vector<std::uint8_t> original_mask = shared_mask;
    const auto original_samples = shared_samples;

    std::vector<BasicResult> read_results(kSharedWorkers);
    {
        StartGate gate;
        std::vector<std::thread> threads;
        threads.reserve(kSharedWorkers);
        for (std::size_t worker = 0; worker < kSharedWorkers; ++worker) {
            threads.emplace_back([&, worker] {
                BasicResult result;
                await_start(gate);
                for (std::size_t round = 0; round < kSharedRounds; ++round) {
                    const auto mono = vp::mono8_from_bgr24(shared_frame);
                    const auto f32 = vp::mono_f32_from_bgr24(shared_frame);
                    const auto masked = vp::mono8_masked_from_bgr24(
                        shared_frame, shared_mask.data(), shared_mask.size());
                    result.operations += 3u;
                    if (mono != expected_mono || f32 != expected_f32 ||
                        !masked || *masked != *expected_masked) {
                        ++result.mismatches;
                    }
                    for (std::size_t r = 0; r < rotations.size(); ++r) {
                        vp::FrameSpectrum128 actual{};
                        const bool ready = vp::analyze_frame_spectrum_128(
                            shared_samples.data(), rotations[r], actual);
                        ++result.operations;
                        if (!ready ||
                            !same_spectrum(actual, expected_spectra[r])) {
                            ++result.mismatches;
                        }
                    }
                    (void)worker;
                }
                read_results[worker] = result;
            });
        }
        release_start(gate, kSharedWorkers);
        for (auto& thread : threads) thread.join();
    }

    std::vector<StreamTrace> stream_baselines;
    stream_baselines.reserve(kStreamWorkers);
    for (std::size_t worker = 0; worker < kStreamWorkers; ++worker) {
        stream_baselines.push_back(run_stream(
            cases[worker % cases.size()], static_cast<std::uint32_t>(worker)));
    }
    std::vector<BasicResult> stream_results(kStreamWorkers);
    {
        StartGate gate;
        std::vector<std::thread> threads;
        threads.reserve(kStreamWorkers);
        for (std::size_t worker = 0; worker < kStreamWorkers; ++worker) {
            threads.emplace_back([&, worker] {
                BasicResult result;
                await_start(gate);
                for (std::size_t repeat = 0; repeat < kStreamRepeats;
                     ++repeat) {
                    const auto actual = run_stream(
                        cases[worker % cases.size()],
                        static_cast<std::uint32_t>(worker));
                    result.operations += actual.frames.size();
                    if (!same_stream_trace(actual, stream_baselines[worker])) {
                        ++result.mismatches;
                    }
                }
                stream_results[worker] = result;
            });
        }
        release_start(gate, kStreamWorkers);
        for (auto& thread : threads) thread.join();
    }

    std::vector<TimedTrace> timed_baselines;
    timed_baselines.reserve(kTimedWorkers);
    for (std::size_t worker = 0; worker < kTimedWorkers; ++worker) {
        timed_baselines.push_back(run_timed(
            cases[worker % cases.size()],
            static_cast<std::uint32_t>(100u + worker)));
    }
    std::vector<BasicResult> timed_results(kTimedWorkers);
    {
        StartGate gate;
        std::vector<std::thread> threads;
        threads.reserve(kTimedWorkers);
        for (std::size_t worker = 0; worker < kTimedWorkers; ++worker) {
            threads.emplace_back([&, worker] {
                BasicResult result;
                await_start(gate);
                for (std::size_t repeat = 0; repeat < kTimedRepeats;
                     ++repeat) {
                    const auto actual = run_timed(
                        cases[worker % cases.size()],
                        static_cast<std::uint32_t>(100u + worker));
                    result.operations += actual.frames.size();
                    if (!same_timed_trace(actual, timed_baselines[worker])) {
                        ++result.mismatches;
                    }
                }
                timed_results[worker] = result;
            });
        }
        release_start(gate, kTimedWorkers);
        for (auto& thread : threads) thread.join();
    }

    std::vector<BankTrace> bank_baselines;
    bank_baselines.reserve(kBankWorkers);
    for (std::size_t worker = 0; worker < kBankWorkers; ++worker) {
        bank_baselines.push_back(
            run_bank(static_cast<std::uint32_t>(worker)));
    }
    std::vector<BasicResult> bank_results(kBankWorkers);
    {
        StartGate gate;
        std::vector<std::thread> threads;
        threads.reserve(kBankWorkers);
        for (std::size_t worker = 0; worker < kBankWorkers; ++worker) {
            threads.emplace_back([&, worker] {
                BasicResult result;
                await_start(gate);
                for (std::size_t repeat = 0; repeat < kBankRepeats;
                     ++repeat) {
                    const auto actual =
                        run_bank(static_cast<std::uint32_t>(worker));
                    result.operations += actual.first_returns.size();
                    if (!same_bank_trace(actual, bank_baselines[worker])) {
                        ++result.mismatches;
                    }
                }
                bank_results[worker] = result;
            });
        }
        release_start(gate, kBankWorkers);
        for (auto& thread : threads) thread.join();
    }

    std::size_t shared_operations = 0;
    std::size_t shared_mismatches = 0;
    for (const auto& result : read_results) {
        shared_operations += result.operations;
        shared_mismatches += result.mismatches;
    }
    auto collect = [](const std::vector<BasicResult>& results,
                      std::size_t& operations, std::size_t& mismatches) {
        for (const auto& result : results) {
            operations += result.operations;
            mismatches += result.mismatches;
        }
    };
    std::size_t stream_operations = 0;
    std::size_t stream_mismatches = 0;
    std::size_t timed_operations = 0;
    std::size_t timed_mismatches = 0;
    std::size_t bank_operations = 0;
    std::size_t bank_mismatches = 0;
    collect(stream_results, stream_operations, stream_mismatches);
    collect(timed_results, timed_operations, timed_mismatches);
    collect(bank_results, bank_operations, bank_mismatches);

    bool inputs_unchanged = original_frame.size() == shared_frame.byte_count() &&
                            std::memcmp(original_frame.data(), shared_frame.data(),
                                        original_frame.size()) == 0 &&
                            original_mask == shared_mask;
    for (std::size_t i = 0; i < original_samples.size(); ++i) {
        inputs_unchanged = inputs_unchanged &&
                           same_f32(original_samples[i], shared_samples[i]);
    }
    const std::size_t mismatches = shared_mismatches + stream_mismatches +
                                   timed_mismatches + bank_mismatches;
    const std::size_t expected_shared =
        kSharedWorkers * kSharedRounds * (3u + kSpectrumRotations);
    const std::size_t expected_stream =
        kStreamWorkers * kStreamRepeats * kStreamFrames;
    const std::size_t expected_timed =
        kTimedWorkers * kTimedRepeats * kStreamFrames;
    const bool counts_exact =
        shared_operations == expected_shared &&
        stream_operations == expected_stream &&
        timed_operations == expected_timed &&
        bank_operations == kBankWorkers * kBankRepeats * kBankSteps;
    if (mismatches != 0u || !inputs_unchanged || !counts_exact) {
        std::cerr << "FAIL concurrency_contract mismatches=" << mismatches
                  << " inputs_unchanged=" << inputs_unchanged
                  << " counts_exact=" << counts_exact << '\n';
        return 1;
    }
    std::cout << "PASS concurrency_contract threads_per_phase="
              << kSharedWorkers << " phases=4 shared_operations="
              << shared_operations << " stream_pushes=" << stream_operations
              << " timed_pushes=" << timed_operations
              << " bank_insertions=" << (bank_operations * 2u)
              << " mismatches=0 shared_inputs_unchanged=true "
              << "different_configurations=4 all_exact=true\n";
    return 0;
}

} // namespace

int main() {
    try {
        return run_checks();
    } catch (const std::exception& error) {
        std::cerr << "FAIL concurrency_contract exception=" << error.what()
                  << '\n';
        return 1;
    }
}
