#include "vibra/default_stream.hpp"
#include "vibra/period_stats.hpp"
#include "vibra/timed_default_stream.hpp"

#include <array>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

using namespace vibra::portable;

namespace {

int checks = 0;

void expect(bool ok, const char* what) {
    ++checks;
    if (!ok) throw std::runtime_error(std::string("object lifecycle failed: ") + what);
}

template <class T>
bool same_f32(T a, T b) {
    static_assert(sizeof(T) == sizeof(float));
    std::uint32_t x = 0, y = 0;
    std::memcpy(&x, &a, sizeof x);
    std::memcpy(&y, &b, sizeof y);
    return x == y;
}

bool same_f64(double a, double b) {
    std::uint64_t x = 0, y = 0;
    std::memcpy(&x, &a, sizeof x);
    std::memcpy(&y, &b, sizeof y);
    return x == y;
}

bool same_stats(const F1xStatistics& a, const F1xStatistics& b) {
    return same_f32(a.sum_current, b.sum_current) &&
           same_f32(a.sum_respond, b.sum_respond) &&
           same_f32(a.sum_alive, b.sum_alive) &&
           same_f32(a.sum_central, b.sum_central) &&
           same_f32(a.sum_peripheral, b.sum_peripheral) &&
           a.central_vectors == b.central_vectors &&
           a.peripheral_vectors == b.peripheral_vectors &&
           a.respond_lanes == b.respond_lanes && a.evaluated_lanes == b.evaluated_lanes;
}

bool same_publication(const PeriodPublication& a, const PeriodPublication& b) {
    return same_f32(a.f6, b.f6) && same_f32(a.f7, b.f7) &&
           same_f32(a.f8, b.f8) && same_f32(a.f9, b.f9);
}

bool same_frame(const DefaultStreamFrame& a, const DefaultStreamFrame& b) {
    if (a.frame_index != b.frame_index || !same_stats(a.f1x, b.f1x) ||
        !same_f32(a.f1x_ratio, b.f1x_ratio) || !same_f32(a.f1x_delta, b.f1x_delta) ||
        !same_f32(a.mean_current, b.mean_current) ||
        !same_f32(a.mean_respond, b.mean_respond) ||
        a.f1x_history_releases != b.f1x_history_releases ||
        a.period_publication.has_value() != b.period_publication.has_value())
        return false;
    return !a.period_publication ||
           same_publication(*a.period_publication, *b.period_publication);
}

void expect_frame(const std::optional<DefaultStreamFrame>& got,
                  const std::optional<DefaultStreamFrame>& expected, const char* what) {
    expect(got.has_value() && expected.has_value() && same_frame(*got, *expected), what);
}

bool same_ring(const F1xRatioRing128& a, const F1xRatioRing128& b) {
    if (a.rotation != b.rotation || a.primed != b.primed) return false;
    for (std::size_t i = 0; i < a.samples.size(); ++i)
        if (!same_f32(a.samples[i], b.samples[i])) return false;
    return true;
}

bool same_bank(const PeriodStatBank100& a, const PeriodStatBank100& b) {
    if (a.next_index() != b.next_index() || a.total_writes() != b.total_writes() ||
        a.valid_count() != b.valid_count() || !same_f32(a.shared_sum(), b.shared_sum()))
        return false;
    for (std::size_t i = 0; i < PeriodStatBank100::capacity; ++i)
        if (!same_f32(a.first_values()[i], b.first_values()[i]) ||
            !same_f32(a.second_values()[i], b.second_values()[i]))
            return false;
    return true;
}

bool same_clock(const EngineFrameClock& a, const EngineFrameClock& b) {
    return same_f64(a.counter_frequency, b.counter_frequency) &&
           same_f64(a.baseline_counter_seconds, b.baseline_counter_seconds) &&
           same_f64(a.measured_counter_seconds, b.measured_counter_seconds) &&
           same_f64(a.offset_seconds, b.offset_seconds) &&
           same_f64(a.previous_timestamp, b.previous_timestamp) &&
           same_f64(a.elapsed_seconds, b.elapsed_seconds);
}

void expect_default_state(const DefaultStreamAnalyzer& actual,
                          const DefaultStreamAnalyzer& expected) {
    expect(actual.width() == expected.width() && actual.height() == expected.height() &&
               actual.frame_count() == expected.frame_count(),
           "default geometry or frame count differs");
    expect(same_ring(actual.fft_history(), expected.fft_history()), "default ring differs");
    expect(same_bank(actual.period_state().bank, expected.period_state().bank),
           "default period bank differs");
    expect(same_publication(actual.last_period_publication(), expected.last_period_publication()),
           "default last publication differs");
}

void expect_timed_state(const TimedDefaultStreamAnalyzer& actual,
                        const TimedDefaultStreamAnalyzer& expected) {
    expect(actual.width() == expected.width() && actual.height() == expected.height() &&
               actual.frame_count() == expected.frame_count(),
           "timed geometry or frame count differs");
    expect(same_clock(actual.clock_state(), expected.clock_state()), "timed clock differs");
    expect_default_state(actual.stream(), expected.stream());
}

} // namespace

int main() {
    static_assert(std::is_copy_constructible<Bgr24Frame>::value);
    static_assert(std::is_copy_assignable<Bgr24Frame>::value);
    static_assert(std::is_nothrow_move_constructible<Bgr24Frame>::value);
    static_assert(std::is_nothrow_move_assignable<Bgr24Frame>::value);
    static_assert(std::is_nothrow_destructible<Bgr24Frame>::value);
    static_assert(!std::is_default_constructible<Bgr24Frame>::value);
    static_assert(std::is_nothrow_destructible<PeriodStatBank100>::value);
    static_assert(std::is_nothrow_move_constructible<DefaultStreamAnalyzer>::value);
    static_assert(std::is_nothrow_move_assignable<DefaultStreamAnalyzer>::value);
    static_assert(std::is_nothrow_destructible<DefaultStreamAnalyzer>::value);
    static_assert(!std::is_default_constructible<DefaultStreamAnalyzer>::value);
    static_assert(std::is_copy_constructible<DefaultStreamAnalyzer>::value);
    static_assert(std::is_copy_assignable<DefaultStreamAnalyzer>::value);
    static_assert(std::is_nothrow_move_constructible<TimedDefaultStreamAnalyzer>::value);
    static_assert(std::is_nothrow_move_assignable<TimedDefaultStreamAnalyzer>::value);
    static_assert(std::is_nothrow_destructible<TimedDefaultStreamAnalyzer>::value);
    static_assert(!std::is_default_constructible<TimedDefaultStreamAnalyzer>::value);
    static_assert(std::is_copy_constructible<TimedDefaultStreamAnalyzer>::value);
    static_assert(std::is_copy_assignable<TimedDefaultStreamAnalyzer>::value);

    constexpr std::uint32_t width = 16, height = 5;
    constexpr std::size_t count = 24, bytes = static_cast<std::size_t>(width) * height * 3;
    std::vector<std::uint8_t> pixels(bytes * count);
    for (std::size_t n = 0; n < pixels.size(); ++n)
        pixels[n] = static_cast<std::uint8_t>((n * 29u + n / 13u * 7u + 19u) & 255u);
    std::vector<Bgr24Frame> frames;
    for (std::size_t i = 0; i < count; ++i) {
        auto made = Bgr24Frame::copy(pixels.data() + i * bytes, bytes,
                                     static_cast<std::uint32_t>(width),
                                     static_cast<std::uint32_t>(height));
        expect(made.has_value(), "frame factory");
        frames.push_back(std::move(*made));
    }
    expect(!Bgr24Frame::copy(nullptr, bytes, width, height).has_value(), "null frame rejected");
    expect(!Bgr24Frame::copy(pixels.data(), bytes - 1, width, height).has_value(), "short frame rejected");

    {
        Bgr24Frame original = frames[1];
        expect(original.data() != frames[1].data() && original.byte_count() == bytes,
               "frame copy owns separate storage");
        expect(std::memcmp(original.data(), frames[1].data(), bytes) == 0, "frame copy bytes");
        const std::uint8_t* address = original.data();
        Bgr24Frame moved(std::move(original));
        expect(moved.data() == address && moved.byte_count() == bytes, "frame move transfers storage");
        moved = frames[2];
        expect(moved.data() != frames[2].data() &&
                   std::memcmp(moved.data(), frames[2].data(), bytes) == 0,
               "frame copy assignment");
        auto owner = std::make_optional<Bgr24Frame>(frames[3]);
        owner.reset();
        owner.reset();
        expect(!owner.has_value(), "optional repeated release");
        owner.emplace(frames[4]);
        expect(std::memcmp(owner->data(), frames[4].data(), bytes) == 0, "frame re-created");
    }

    {
        PeriodStatBank100 bank;
        std::array<float, 16> first{}, second{};
        for (std::size_t i = 0; i < first.size(); ++i) {
            first[i] = bank.insert_first(static_cast<float>(i) + 0.25f);
            second[i] = bank.insert_second(first[i] * 0.5f - 1.0f);
        }
        const PeriodStatBank100 snapshot = bank;
        PeriodStatBank100 copied;
        copied = snapshot;
        expect(same_bank(copied, snapshot), "bank copy assignment");
        PeriodStatBank100 moved(std::move(copied));
        expect(same_bank(moved, snapshot), "bank move transfer");
        for (std::size_t i = 0; i < 33; ++i)
            static_cast<void>(bank.insert_first(static_cast<float>(i) - 9.0f));
        expect(same_bank(moved, snapshot), "bank copy is independent");
        moved = PeriodStatBank100{};
        expect(moved.total_writes() == 0 && moved.valid_count() == 0 &&
                   same_f32(moved.shared_sum(), 0.0f),
               "bank move assignment");
        auto owner = std::make_optional<PeriodStatBank100>(bank);
        owner.reset();
        owner.reset();
        expect(!owner.has_value(), "bank repeated release");
    }

    std::array<DefaultStreamFrame, count> expected_default{};
    {
        DefaultStreamAnalyzer reference(width, height);
        for (std::size_t i = 0; i < count; ++i) {
            auto got = reference.push(frames[i], 0.125 + static_cast<double>(i) * 0.03125);
            expect(got.has_value(), "default reference accepted");
            expected_default[i] = *got;
        }
        {
            DefaultStreamAnalyzer source(width, height);
            for (std::size_t i = 0; i < 6; ++i)
                expect_frame(source.push(frames[i], 0.125 + i * 0.03125),
                             std::optional<DefaultStreamFrame>(expected_default[i]), "default source prefix");
            DefaultStreamAnalyzer copy(source);
            DefaultStreamAnalyzer destination(32, 6);
            destination = source;
            for (std::size_t i = 6; i < count; ++i) {
                const double t = 0.125 + i * 0.03125;
                expect_frame(source.push(frames[i], t),
                             std::optional<DefaultStreamFrame>(expected_default[i]), "default source remainder");
                expect_frame(copy.push(frames[i], t),
                             std::optional<DefaultStreamFrame>(expected_default[i]), "default copied analyzer");
                expect_frame(destination.push(frames[i], t),
                             std::optional<DefaultStreamFrame>(expected_default[i]), "default assigned analyzer");
            }
            expect_default_state(source, reference);
            expect_default_state(copy, reference);
            expect_default_state(destination, reference);

            copy.reset();
            copy.reset();
            expect(copy.frame_count() == 0, "default repeated reset");
            for (std::size_t i = 0; i < count; ++i)
                expect_frame(copy.push(frames[i], 0.125 + i * 0.03125),
                             std::optional<DefaultStreamFrame>(expected_default[i]), "default reset reuse");
            expect_default_state(copy, reference);

            DefaultStreamAnalyzer moving(std::move(source));
            expect_default_state(moving, reference);
            source = DefaultStreamAnalyzer(width, height);
            for (std::size_t i = 0; i < count; ++i)
                expect_frame(source.push(frames[i], 0.125 + i * 0.03125),
                             std::optional<DefaultStreamFrame>(expected_default[i]), "default moved-from reassignment");
            expect_default_state(source, reference);
            destination = std::move(moving);
            expect_default_state(destination, reference);
        }
        auto owner = std::make_optional<DefaultStreamAnalyzer>(width, height);
        static_cast<void>(owner->push(frames[0], 0.125));
        owner.reset();
        owner.reset();
        expect(!owner.has_value(), "default owner repeated release");
        owner.emplace(width, height);
        for (std::size_t i = 0; i < count; ++i)
            expect_frame(owner->push(frames[i], 0.125 + i * 0.03125),
                         std::optional<DefaultStreamFrame>(expected_default[i]), "default re-created");
        expect_default_state(*owner, reference);
    }

    std::array<DefaultStreamFrame, 10> expected_timed{};
    {
        TimedDefaultStreamAnalyzer reference(width, height, 512.0, 0.25);
        expect(reference.start_engine(128, 0.0), "timed reference start");
        for (std::size_t i = 0; i < expected_timed.size(); ++i) {
            auto got = reference.push(frames[i], 128 + static_cast<std::int64_t>(i * 16),
                                      0.0625 + static_cast<double>(i) * 0.015625);
            expect(got.has_value(), "timed reference accepted");
            expected_timed[i] = *got;
        }
        TimedDefaultStreamAnalyzer source(width, height, 512.0, 0.25);
        expect(source.start_engine(128, 0.0), "timed source start");
        for (std::size_t i = 0; i < 4; ++i)
            expect_frame(source.push(frames[i], 128 + static_cast<std::int64_t>(i * 16),
                                     0.0625 + i * 0.015625),
                         std::optional<DefaultStreamFrame>(expected_timed[i]), "timed source prefix");
        TimedDefaultStreamAnalyzer copy(source);
        TimedDefaultStreamAnalyzer assigned(width, height, 1024.0, -0.25);
        assigned = source;
        for (std::size_t i = 4; i < expected_timed.size(); ++i) {
            const auto ticks = 128 + static_cast<std::int64_t>(i * 16);
            const double timestamp = 0.0625 + i * 0.015625;
            expect_frame(source.push(frames[i], ticks, timestamp),
                         std::optional<DefaultStreamFrame>(expected_timed[i]), "timed source remainder");
            expect_frame(copy.push(frames[i], ticks, timestamp),
                         std::optional<DefaultStreamFrame>(expected_timed[i]), "timed copied analyzer");
            expect_frame(assigned.push(frames[i], ticks, timestamp),
                         std::optional<DefaultStreamFrame>(expected_timed[i]), "timed assigned analyzer");
        }
        expect_timed_state(source, reference);
        expect_timed_state(copy, reference);
        expect_timed_state(assigned, reference);
        TimedDefaultStreamAnalyzer moving(std::move(source));
        expect_timed_state(moving, reference);
        source = TimedDefaultStreamAnalyzer(width, height, 512.0, 0.25);
        expect(source.start_engine(128, 0.0), "timed moved-from reinitialized");
        for (std::size_t i = 0; i < expected_timed.size(); ++i)
            expect_frame(source.push(frames[i], 128 + static_cast<std::int64_t>(i * 16),
                                     0.0625 + i * 0.015625),
                         std::optional<DefaultStreamFrame>(expected_timed[i]), "timed moved-from reuse");
        expect_timed_state(source, reference);
        assigned = std::move(moving);
        expect_timed_state(assigned, reference);
        auto owner = std::make_optional<TimedDefaultStreamAnalyzer>(width, height, 512.0, 0.25);
        expect(owner->start_engine(128, 0.0), "timed owner start");
        owner.reset();
        owner.reset();
        expect(!owner.has_value(), "timed owner repeated release");
        owner.emplace(width, height, 512.0, 0.25);
        expect(owner->start_engine(128, 0.0), "timed re-created start");
        for (std::size_t i = 0; i < expected_timed.size(); ++i)
            expect_frame(owner->push(frames[i], 128 + static_cast<std::int64_t>(i * 16),
                                     0.0625 + i * 0.015625),
                         std::optional<DefaultStreamFrame>(expected_timed[i]), "timed re-created");
        expect_timed_state(*owner, reference);
    }

    bool default_invalid = false, timed_invalid = false;
    try { DefaultStreamAnalyzer bad(7, 5); static_cast<void>(bad); }
    catch (const std::invalid_argument&) { default_invalid = true; }
    try { TimedDefaultStreamAnalyzer bad(width, height, 0.0, 0.25); static_cast<void>(bad); }
    catch (const std::invalid_argument&) { timed_invalid = true; }
    expect(default_invalid && timed_invalid, "constructor failure is an exception without an object");
    std::cout << "PASS object_lifecycle value_types=4 checks=" << checks
              << " copy_move_isolated=true reset_reuse_exact=true owner_repeated_reset_safe=true invalid_ctor_rejected=true\n";
    return 0;
}
