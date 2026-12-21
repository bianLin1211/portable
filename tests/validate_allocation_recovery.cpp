#include "vibra/default_stream.hpp"
#include "vibra/frame.hpp"
#include "vibra/timed_default_stream.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <new>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

// Local failure injection for the statically linked library.  The library has
// no allocation hook and no knowledge of this executable's allocator.
namespace allocation_probe {

bool armed = false;
std::size_t failure_index = 0;
std::size_t requests = 0;
std::size_t live = 0;

void* allocate(std::size_t size) {
    if (armed) {
        ++requests;
        if (failure_index != 0 && requests == failure_index) {
            throw std::bad_alloc();
        }
    }
    void* pointer = std::malloc(size == 0 ? 1 : size);
    if (pointer == nullptr) {
        throw std::bad_alloc();
    }
    ++live;
    return pointer;
}

void release(void* pointer) noexcept {
    if (pointer != nullptr) {
        std::free(pointer);
        --live;
    }
}

void begin(std::size_t fail_at) noexcept {
    armed = true;
    failure_index = fail_at;
    requests = 0;
}

void stop() noexcept {
    armed = false;
    failure_index = 0;
}

} // namespace allocation_probe

void* operator new(std::size_t size) {
    return allocation_probe::allocate(size);
}

void* operator new[](std::size_t size) {
    return allocation_probe::allocate(size);
}

void operator delete(void* pointer) noexcept {
    allocation_probe::release(pointer);
}

void operator delete[](void* pointer) noexcept {
    allocation_probe::release(pointer);
}

void operator delete(void* pointer, std::size_t) noexcept {
    allocation_probe::release(pointer);
}

void operator delete[](void* pointer, std::size_t) noexcept {
    allocation_probe::release(pointer);
}

namespace {

namespace vp = vibra::portable;

constexpr std::uint32_t kWidth = 16;
constexpr std::uint32_t kHeight = 5;
constexpr std::size_t kPixels = static_cast<std::size_t>(kWidth) * kHeight;
constexpr std::size_t kBytes = kPixels * 3;
constexpr std::size_t kFrames = 8;
using RawBytes = std::array<std::uint8_t, kBytes>;
using RawMask = std::array<std::uint8_t, kPixels>;

std::size_t g_checks = 0;
std::size_t g_failures = 0;
std::size_t g_recoveries = 0;

class TestFailure : public std::runtime_error {
public:
    explicit TestFailure(const char* message) : std::runtime_error(message) {}
};

void expect(bool condition, const char* message) {
    ++g_checks;
    if (!condition) {
        throw TestFailure(message);
    }
}

struct ProbeScope {
    explicit ProbeScope(std::size_t fail_at) noexcept {
        allocation_probe::begin(fail_at);
    }

    ~ProbeScope() noexcept {
        allocation_probe::stop();
    }

    ProbeScope(const ProbeScope&) = delete;
    ProbeScope& operator=(const ProbeScope&) = delete;

    std::size_t requests() const noexcept {
        return allocation_probe::requests;
    }
};

std::size_t live_allocations() noexcept {
    return allocation_probe::live;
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
    static_assert(sizeof(a) == sizeof(ua), "binary64 size changed");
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

void fill_raw(RawBytes& raw, std::size_t frame_index) {
    std::uint32_t state =
        0xA11CE001u ^ static_cast<std::uint32_t>(frame_index + 1u) * 0x9E3779B9u;
    for (std::size_t pixel = 0; pixel < kPixels; ++pixel) {
        const std::uint32_t a = next_u32(state);
        const std::uint32_t b = next_u32(state);
        const std::size_t at = pixel * 3u;
        raw[at] = static_cast<std::uint8_t>(a >> 24u);
        raw[at + 1u] = static_cast<std::uint8_t>(a >> 8u);
        raw[at + 2u] = static_cast<std::uint8_t>(b >> 16u);
    }
}

vp::Bgr24Frame make_frame(std::size_t frame_index) {
    RawBytes raw{};
    fill_raw(raw, frame_index);
    auto created = vp::Bgr24Frame::copy(raw.data(), raw.size(), kWidth, kHeight);
    if (!created) {
        throw TestFailure("fixture frame allocation unexpectedly returned nullopt");
    }
    return std::move(*created);
}

vp::PeriodBiquadTaps alternate_taps() noexcept {
    vp::PeriodBiquadTaps taps{};
    taps.a0 = 0.375f;
    taps.a1 = -0.25f;
    taps.a2 = 0.125f;
    taps.b1 = -0.5f;
    taps.b2 = 0.0625f;
    return taps;
}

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

struct StreamProof {
    std::uint64_t frame_count = 0;
    vp::F1xRatioRing128 history{};
    vp::PeriodTrackerState period{};
    vp::PeriodPublication last_publication{};
    vp::FrameSpectrum128 spectrum{};
    bool spectrum_ok = false;
};

StreamProof capture(const vp::DefaultStreamAnalyzer& analyzer) {
    StreamProof proof{};
    proof.frame_count = analyzer.frame_count();
    proof.history = analyzer.fft_history();
    proof.period = analyzer.period_state();
    proof.last_publication = analyzer.last_period_publication();
    proof.spectrum_ok = analyzer.analyze_spectrum(proof.spectrum);
    return proof;
}

bool same_proof(const StreamProof& a, const StreamProof& b) noexcept {
    return a.frame_count == b.frame_count &&
           a.spectrum_ok == b.spectrum_ok &&
           same_history(a.history, b.history) &&
           same_period_state(a.period, b.period) &&
           same_publication(a.last_publication, b.last_publication) &&
           same_spectrum(a.spectrum, b.spectrum);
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

struct TimedProof {
    vp::EngineFrameClock clock{};
    StreamProof stream{};
};

TimedProof capture(const vp::TimedDefaultStreamAnalyzer& analyzer) {
    TimedProof proof{};
    proof.clock = analyzer.clock_state();
    proof.stream = capture(analyzer.stream());
    return proof;
}

bool same_proof(const TimedProof& a, const TimedProof& b) noexcept {
    return same_clock(a.clock, b.clock) && same_proof(a.stream, b.stream);
}

void test_frame_failures(const vp::Bgr24Frame& source, const RawBytes& raw,
                         const RawMask& mask) {
    const std::vector<std::uint8_t> expected_mono = vp::mono8_from_bgr24(source);
    const std::vector<float> expected_float = vp::mono_f32_from_bgr24(source);
    const auto expected_masked = vp::mono8_masked_from_bgr24(
        source, mask.data(), mask.size());
    expect(expected_masked.has_value(), "masked reference must be present");
    const std::size_t baseline = live_allocations();

    {
        bool accepted = true;
        std::size_t requested = 0;
        {
            ProbeScope probe(1);
            const auto rejected = vp::Bgr24Frame::copy(
                nullptr, raw.size(), kWidth, kHeight);
            accepted = rejected.has_value();
            requested = probe.requests();
        }
        expect(!accepted && requested == 0,
               "null image is rejected before allocation");
    }
    {
        bool accepted = true;
        std::size_t requested = 0;
        {
            ProbeScope probe(1);
            const auto rejected = vp::Bgr24Frame::copy(
                raw.data(), raw.size() - 1, kWidth, kHeight);
            accepted = rejected.has_value();
            requested = probe.requests();
        }
        expect(!accepted && requested == 0,
               "length mismatch precedes allocation");
    }
    expect(live_allocations() == baseline, "rejected copies leave no allocation");

    {
        std::optional<vp::Bgr24Frame> result;
        bool threw = false;
        std::size_t requested = 0;
        {
            ProbeScope probe(1);
            try {
                result = vp::Bgr24Frame::copy(raw.data(), raw.size(),
                                               kWidth, kHeight);
            } catch (const std::bad_alloc&) {
                threw = true;
            }
            requested = probe.requests();
        }
        expect(threw, "copy propagates injected bad_alloc");
        expect(requested == 1, "copy has one storage allocation stage");
        expect(!result.has_value(), "failed copy exposes no partial frame");
        expect(live_allocations() == baseline, "failed copy releases its storage");
        ++g_failures;

        result = vp::Bgr24Frame::copy(raw.data(), raw.size(), kWidth, kHeight);
        expect(result.has_value() && result->width() == kWidth &&
                   result->height() == kHeight &&
                   result->byte_count() == raw.size(),
               "copy succeeds on retry");
        expect(result.has_value() &&
                   std::memcmp(result->data(), raw.data(), raw.size()) == 0,
               "retried copy preserves all source bytes");
        ++g_recoveries;
    }
    expect(live_allocations() == baseline, "completed copy releases on scope exit");

    {
        std::vector<std::uint8_t> result;
        bool threw = false;
        std::size_t requested = 0;
        {
            ProbeScope probe(1);
            try {
                result = vp::mono8_from_bgr24(source);
            } catch (const std::bad_alloc&) {
                threw = true;
            }
            requested = probe.requests();
        }
        expect(threw && requested == 1, "mono8 allocation failure propagates");
        expect(result.empty(), "failed mono8 returns no partial vector");
        expect(live_allocations() == baseline, "failed mono8 frees its buffer");
        ++g_failures;

        result = vp::mono8_from_bgr24(source);
        expect(result == expected_mono, "mono8 equals reference after retry");
        ++g_recoveries;
    }
    expect(live_allocations() == baseline, "mono8 result releases on scope exit");

    {
        bool accepted = true;
        std::size_t requested = 0;
        bool short_mask = false;
        {
            ProbeScope probe(1);
            const auto no_mask = vp::mono8_masked_from_bgr24(source, nullptr, 0);
            const auto short_result = vp::mono8_masked_from_bgr24(
                source, mask.data(), mask.size() - 1);
            accepted = no_mask.has_value();
            short_mask = short_result.has_value();
            requested = probe.requests();
        }
        expect(!accepted && !short_mask && requested == 0,
               "invalid masks are rejected before allocation");
    }
    expect(live_allocations() == baseline, "rejected masks allocate nothing");

    {
        std::optional<std::vector<std::uint8_t>> result;
        bool threw = false;
        std::size_t requested = 0;
        {
            ProbeScope probe(1);
            try {
                result = vp::mono8_masked_from_bgr24(source, mask.data(), mask.size());
            } catch (const std::bad_alloc&) {
                threw = true;
            }
            requested = probe.requests();
        }
        expect(threw && requested == 1, "masked conversion propagates allocation failure");
        expect(!result.has_value(), "failed masked conversion provides no value");
        expect(live_allocations() == baseline, "failed masked conversion frees its buffer");
        ++g_failures;

        result = vp::mono8_masked_from_bgr24(source, mask.data(), mask.size());
        expect(result.has_value() && *result == *expected_masked,
               "masked conversion equals reference after retry");
        ++g_recoveries;
    }
    expect(live_allocations() == baseline, "masked result releases on scope exit");

    for (std::size_t stage = 1; stage <= 2; ++stage) {
        std::vector<float> result;
        bool threw = false;
        std::size_t requested = 0;
        {
            ProbeScope probe(stage);
            try {
                result = vp::mono_f32_from_bgr24(source);
            } catch (const std::bad_alloc&) {
                threw = true;
            }
            requested = probe.requests();
        }
        expect(threw && requested == stage,
               "float conversion propagates failure at each conversion stage");
        expect(result.empty(), "failed float conversion returns no partial vector");
        expect(live_allocations() == baseline,
               "failed float conversion releases prior intermediate buffer");
        ++g_failures;

        result = vp::mono_f32_from_bgr24(source);
        expect(result.size() == expected_float.size(), "retried float length matches");
        bool exact = result.size() == expected_float.size();
        for (std::size_t i = 0; i < result.size() && exact; ++i) {
            exact = same_f32(result[i], expected_float[i]);
        }
        expect(exact, "retried float conversion is bit-exact");
        ++g_recoveries;
    }
    expect(live_allocations() == baseline, "float result releases on scope exit");
    expect(std::memcmp(source.data(), raw.data(), raw.size()) == 0,
           "input frame is unchanged by every failure and retry");
}

void test_default_failures(const std::vector<vp::Bgr24Frame>& frames) {
    std::array<vp::DefaultStreamFrame, kFrames> expected_frames{};
    std::array<StreamProof, kFrames> expected_proofs{};
    auto timestamp = [](std::size_t i) noexcept {
        return 0.125 + static_cast<double>(i) * 0.03125;
    };

    vp::DefaultStreamAnalyzer baseline(kWidth, kHeight);
    for (std::size_t i = 0; i < kFrames; ++i) {
        const auto published = baseline.push(frames[i], timestamp(i));
        expect(published.has_value(), "reference stream accepts fixture frame");
        expected_frames[i] = *published;
        expected_proofs[i] = capture(baseline);
    }
    const std::size_t baseline_live = live_allocations();

    {
        bool invalid = false;
        try {
            vp::DefaultStreamAnalyzer bad(7, kHeight);
            (void)bad;
        } catch (const std::invalid_argument&) {
            invalid = true;
        }
        expect(invalid, "invalid stream width throws invalid_argument");
    }
    expect(live_allocations() == baseline_live,
           "invalid stream constructor leaves no storage");

    {
        bool threw = false;
        std::size_t requested = 0;
        {
            ProbeScope probe(1);
            try {
                vp::DefaultStreamAnalyzer failed(kWidth, kHeight);
                (void)failed;
            } catch (const std::bad_alloc&) {
                threw = true;
            }
            requested = probe.requests();
        }
        expect(threw && requested == 1,
               "stream constructor propagates its one allocation failure");
        expect(live_allocations() == baseline_live,
               "failed stream constructor leaves no previous-image storage");
        ++g_failures;
    }

    vp::DefaultStreamAnalyzer victim(kWidth, kHeight);
    expect(live_allocations() == baseline_live + 1,
           "successful reconstructed stream owns exactly one image buffer");
    ++g_recoveries;

    // A second fresh stream follows the accepted sequence independently of
    // every failed or retried call on the victim.
    vp::DefaultStreamAnalyzer independent(kWidth, kHeight);
    {
        bool accepted = true;
        std::size_t requested = 0;
        {
        ProbeScope probe(1);
        const double invalid_timestamp =
            std::numeric_limits<double>::quiet_NaN();
        const auto rejected = victim.push(frames[0], invalid_timestamp);
        accepted = rejected.has_value();
        requested = probe.requests();
        }
        expect(!accepted && requested == 0,
               "invalid timestamp is rejected before allocation");
    }
    expect(same_proof(capture(victim), capture(independent)),
           "rejected stream push preserves the fresh state");

    for (std::size_t i = 0; i < kFrames; ++i) {
        for (std::size_t stage = 1; stage <= 2; ++stage) {
            const StreamProof before = capture(victim);
            std::optional<vp::DefaultStreamFrame> result;
            bool threw = false;
            std::size_t requested = 0;
            {
                ProbeScope probe(stage);
                try {
                    result = victim.push(frames[i], timestamp(i));
                } catch (const std::bad_alloc&) {
                    threw = true;
                }
                requested = probe.requests();
            }
            expect(threw && requested == stage,
                   "stream push propagates failure at each luminance stage");
            expect(!result.has_value(), "failed stream push returns no frame");
            expect(live_allocations() == baseline_live + 2,
                   "failed stream push releases every transient buffer");
            expect(same_proof(capture(victim), before),
                   "failed stream push preserves the complete observable state");
            expect(same_proof(capture(victim), capture(independent)),
                   "failed stream push leaves victim equal to independent stream");
            ++g_failures;
        }

        const auto published = victim.push(frames[i], timestamp(i));
        expect(published.has_value(), "stream push succeeds on retry");
        expect(published.has_value() &&
                   same_default_frame(*published, expected_frames[i]),
               "retried stream frame is bit-exact against reference");
        expect(same_proof(capture(victim), expected_proofs[i]),
               "retried stream state is bit-exact against reference");
        expect(live_allocations() == baseline_live + 2,
               "successful stream push retains only owned image buffers");
        ++g_recoveries;

        const auto reference_frame = independent.push(frames[i], timestamp(i));
        expect(reference_frame.has_value() &&
                   same_default_frame(*reference_frame, *published),
               "independent stream accepts the same retry bit-exactly");
    }
    expect(same_proof(capture(victim), capture(independent)),
           "recovered stream finishes indistinguishable from fresh reference");
}

void test_timed_failures(const std::vector<vp::Bgr24Frame>& frames) {
    const vp::PeriodBiquadTaps taps = alternate_taps();
    auto timestamp = [](std::size_t i) noexcept {
        return 0.0625 + static_cast<double>(i) * 0.015625;
    };
    auto ticks = [](std::size_t i) noexcept {
        return static_cast<std::int64_t>(256u + i * 32u);
    };

    std::array<vp::DefaultStreamFrame, kFrames> expected_frames{};
    std::array<TimedProof, kFrames> expected_proofs{};
    vp::TimedDefaultStreamAnalyzer baseline(kWidth, kHeight, 1024.0, 0.25, taps);
    expect(baseline.start_engine(256), "reference timed stream accepts startup seed");
    for (std::size_t i = 0; i < kFrames; ++i) {
        const auto published = baseline.push(frames[i], ticks(i), timestamp(i));
        expect(published.has_value(), "reference timed stream accepts fixture frame");
        expected_frames[i] = *published;
        expected_proofs[i] = capture(baseline);
    }
    const std::size_t baseline_live = live_allocations();

    {
        bool invalid = false;
        try {
            vp::TimedDefaultStreamAnalyzer bad(
                kWidth, kHeight, -1.0, 0.25, taps);
            (void)bad;
        } catch (const std::invalid_argument&) {
            invalid = true;
        }
        expect(invalid, "invalid clock parameters throw invalid_argument");
    }
    {
        bool invalid = false;
        try {
            vp::TimedDefaultStreamAnalyzer bad(
                kWidth, kHeight - 1u, 1024.0, 0.25, taps);
            (void)bad;
        } catch (const std::invalid_argument&) {
            invalid = true;
        }
        expect(invalid, "invalid geometry throws from timed constructor");
    }
    expect(live_allocations() == baseline_live,
           "invalid timed constructors leave no owned buffer");

    {
        bool threw = false;
        std::size_t requested = 0;
        {
            ProbeScope probe(1);
            try {
                vp::TimedDefaultStreamAnalyzer failed(
                    kWidth, kHeight, 1024.0, 0.25, taps);
                (void)failed;
            } catch (const std::bad_alloc&) {
                threw = true;
            }
            requested = probe.requests();
        }
        expect(threw && requested == 1,
               "timed constructor propagates stream storage failure");
        expect(live_allocations() == baseline_live,
               "failed timed constructor leaves no stream buffer");
        ++g_failures;
    }

    vp::TimedDefaultStreamAnalyzer victim(
        kWidth, kHeight, 1024.0, 0.25, taps);
    vp::TimedDefaultStreamAnalyzer independent(
        kWidth, kHeight, 1024.0, 0.25, taps);
    expect(live_allocations() == baseline_live + 2,
           "reconstructed timed stream and fresh peer own one buffer each");
    ++g_recoveries;

    {
        bool started = false;
        std::size_t requested = 0;
        {
        ProbeScope probe(1);
        started = victim.start_engine(256);
        requested = probe.requests();
        }
        expect(started && requested == 0,
               "timed stream startup succeeds without dynamic allocation");
        expect(independent.start_engine(256),
               "fresh timed peer accepts the same startup seed");
    }
    expect(same_proof(capture(victim), capture(independent)),
           "fresh victim starts in the same clock and stream state as reference");

    for (std::size_t i = 0; i < kFrames; ++i) {
        const TimedProof before = capture(victim);
        for (std::size_t stage = 1; stage <= 2; ++stage) {
            std::optional<vp::DefaultStreamFrame> result;
            bool threw = false;
            std::size_t requested = 0;
            {
                ProbeScope probe(stage);
                try {
                    result = victim.push(frames[i], ticks(i), timestamp(i));
                } catch (const std::bad_alloc&) {
                    threw = true;
                }
                requested = probe.requests();
            }
            expect(threw && requested == stage,
                   "timed push propagates stream failure at each stage");
            expect(!result.has_value(), "failed timed push returns no frame");
            expect(live_allocations() == baseline_live + 2,
                   "failed timed push releases every transient stream buffer");
            expect(same_proof(capture(victim), before),
                   "failed timed push rolls back both candidate clock and stream");
            ++g_failures;
        }

        const auto published = victim.push(frames[i], ticks(i), timestamp(i));
        expect(published.has_value(), "timed push succeeds on retry");
        const auto peer_published =
            independent.push(frames[i], ticks(i), timestamp(i));
        expect(peer_published.has_value(),
               "independent timed peer accepts the same retry");
        expect(published.has_value() &&
                   same_default_frame(*published, expected_frames[i]),
               "retried timed frame is bit-exact against reference");
        expect(same_proof(capture(victim), expected_proofs[i]),
               "retried timed clock and stream are bit-exact against reference");
        expect(same_proof(capture(victim), capture(independent)),
               "recovered timed stream equals independent peer bit-exactly");
        expect(live_allocations() == baseline_live + 2,
               "successful timed push retains only its owned image buffer");
        ++g_recoveries;
    }

    {
        bool accepted = true;
        std::size_t requested = 0;
        {
            ProbeScope probe(1);
            const double invalid_timestamp =
                std::numeric_limits<double>::quiet_NaN();
            const auto rejected = victim.push(
                frames[0], ticks(0) + 32, invalid_timestamp);
            accepted = rejected.has_value();
            requested = probe.requests();
        }
        expect(!accepted && requested == 0,
               "invalid timed timestamp is rejected before allocation");
    }
    expect(same_proof(capture(victim), expected_proofs[kFrames - 1u]),
           "rejected timed push preserves final recovered state");
}

} // namespace

int main() {
    try {
        const std::size_t initial_live = live_allocations();
        {
            RawMask mask{};
            for (std::size_t i = 0; i < mask.size(); ++i) {
                mask[i] = static_cast<std::uint8_t>((i * 29u + 7u) & 0xffu);
            }
            std::vector<vp::Bgr24Frame> frames;
            frames.reserve(kFrames);
            for (std::size_t i = 0; i < kFrames; ++i) {
                frames.push_back(make_frame(i));
            }
            RawBytes raw_zero{};
            fill_raw(raw_zero, 0);
            expect(std::memcmp(frames[0].data(), raw_zero.data(), raw_zero.size()) == 0,
                   "fixture frame zero matches its independent byte recipe");
            test_frame_failures(frames[0], raw_zero, mask);
            test_default_failures(frames);
            test_timed_failures(frames);
        }
        expect(live_allocations() == initial_live,
               "validator-owned fixtures release all of their allocations");
        expect(g_failures == 39 && g_recoveries == 23,
               "validator executed the planned failure and recovery matrix");
        std::cout << "PASS allocation_recovery allocating_entry_points=8 "
                     "allocation_stages=11 injected_failures=" << g_failures
                  << " successful_recoveries=" << g_recoveries
                  << " checks=" << g_checks
                  << " live_allocations_zero=true caller_inputs_unchanged=true "
                     "strong_state_verified=true\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL allocation_recovery " << error.what() << '\n';
        return 1;
    }
}
