#include "vibra/default_stream.hpp"
#include "vibra/timed_default_stream.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace {
namespace vp = vibra::portable;
using Frame = vp::DefaultStreamFrame;
constexpr std::size_t kFrames = 6;
std::size_t checks = 0;
struct Failure { const char* text; };
void check(bool ok, const char* text) { ++checks; if (!ok) throw Failure{text}; }

bool same_f32(float a, float b) noexcept {
    std::uint32_t x = 0, y = 0;
    std::memcpy(&x, &a, 4); std::memcpy(&y, &b, 4);
    return x == y;
}
bool same_frame(const Frame& a, const Frame& b) noexcept {
    return a.frame_index == b.frame_index &&
        same_f32(a.f1x.sum_current, b.f1x.sum_current) &&
        same_f32(a.f1x.sum_respond, b.f1x.sum_respond) &&
        same_f32(a.f1x.sum_alive, b.f1x.sum_alive) &&
        same_f32(a.f1x.sum_central, b.f1x.sum_central) &&
        same_f32(a.f1x.sum_peripheral, b.f1x.sum_peripheral) &&
        a.f1x.central_vectors == b.f1x.central_vectors &&
        a.f1x.peripheral_vectors == b.f1x.peripheral_vectors &&
        a.f1x.respond_lanes == b.f1x.respond_lanes &&
        a.f1x.evaluated_lanes == b.f1x.evaluated_lanes &&
        same_f32(a.f1x_ratio, b.f1x_ratio) &&
        same_f32(a.f1x_delta, b.f1x_delta) &&
        same_f32(a.mean_current, b.mean_current) &&
        same_f32(a.mean_respond, b.mean_respond) &&
        a.f1x_history_releases == b.f1x_history_releases &&
        a.period_publication.has_value() == b.period_publication.has_value() &&
        (!a.period_publication ||
         (same_f32(a.period_publication->f6, b.period_publication->f6) &&
          same_f32(a.period_publication->f7, b.period_publication->f7) &&
          same_f32(a.period_publication->f8, b.period_publication->f8) &&
          same_f32(a.period_publication->f9, b.period_publication->f9)));
}
bool same_clock(const vp::EngineFrameClock& a, const vp::EngineFrameClock& b) noexcept {
    return std::memcmp(&a, &b, sizeof(a)) == 0;
}
vp::Bgr24Frame make_frame(std::uint32_t w, std::uint32_t h, std::size_t f, std::uint32_t seed) {
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(w) * h * 3);
    std::uint32_t s = seed ^ static_cast<std::uint32_t>((f + 1) * 2654435761u);
    for (auto& byte : bytes) {
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        byte = static_cast<std::uint8_t>(s >> 24);
    }
    auto frame = vp::Bgr24Frame::copy(bytes.data(), bytes.size(), w, h);
    if (!frame) throw Failure{"fixture copy"};
    return std::move(*frame);
}
template <class F> bool invalid_geometry(F&& fn) {
    try { fn(); } catch (const std::invalid_argument&) { return true; }
    return false;
}

void default_lifecycle(const std::array<vp::Bgr24Frame, kFrames>& frames,
                       const vp::Bgr24Frame& wrong) {
    for (std::uint32_t w : {0u, 1u, 7u, 9u, 15u})
        check(invalid_geometry([&] { vp::DefaultStreamAnalyzer a(w, 5); }),
              "invalid stream width");
    for (std::uint32_t h : {0u, 1u, 4u})
        check(invalid_geometry([&] { vp::DefaultStreamAnalyzer a(16, h); }),
              "invalid stream height");
    bool huge_rejected = false;
    try {
        vp::DefaultStreamAnalyzer a(0xfffffff8u, 0xffffffffu);
        (void)a;
    } catch (const std::exception&) {
        huge_rejected = true;
    }
    check(huge_rejected, "oversized stream storage request rejected without a live object");
    const auto time = [](std::size_t i) { return 0.125 + 0.03125 * static_cast<double>(i); };
    std::array<Frame, kFrames> baseline{};
    {
        vp::DefaultStreamAnalyzer a(16, 5);
        for (std::size_t i = 0; i < kFrames; ++i) {
            auto p = a.push(frames[i], time(i));
            check(p.has_value(), "baseline accepted"); baseline[i] = *p;
        }
    }
    vp::DefaultStreamAnalyzer reused(16, 5);
    for (int cycle = 0; cycle < 3; ++cycle) {
        reused.reset();
        reused.reset();
        check(reused.frame_count() == 0 && reused.width() == 16 && reused.height() == 5,
              "repeated reset clears count and preserves configuration");
        for (std::size_t i = 0; i < kFrames; ++i) {
            auto p = reused.push(frames[i], time(i));
            check(p.has_value() && same_frame(*p, baseline[i]), "reuse after repeated reset");
        }
    }
    reused.reset();
    for (std::size_t i = 0; i < 3; ++i) {
        auto p = reused.push(frames[i], time(i));
        check(p.has_value(), "prefix before rejections");
    }
    check(!reused.push(wrong, 0.5).has_value(), "geometrically wrong frame rejected");
    check(!reused.push(frames[0], std::numeric_limits<double>::quiet_NaN()).has_value(),
          "NaN elapsed time rejected");
    check(!reused.push(frames[0], std::numeric_limits<double>::infinity()).has_value(),
          "infinite elapsed time rejected");
    check(!reused.push(frames[3], time(2)).has_value(), "non-increasing elapsed time rejected");
    check(reused.frame_count() == 3, "rejections preserve accepted count");
    auto retry = reused.push(frames[3], time(3));
    check(retry.has_value() && same_frame(*retry, baseline[3]),
          "rejected calls do not disturb next accepted frame");
    vp::FrameSpectrum128 spectrum{};
    check(reused.analyze_spectrum(spectrum), "history remains usable after rejections");
    reused.reset();
    vp::FrameSpectrum128 cleared{};
    cleared.tension.f5x = 1.0f;
    check(!reused.analyze_spectrum(cleared), "analysis after reset is unavailable");
    check(same_f32(cleared.tension.f5x, 0.0f), "unavailable analysis clears output");
}

void timed_lifecycle(const std::array<vp::Bgr24Frame, kFrames>& frames,
                     const vp::Bgr24Frame& wrong) {
    using T = vp::TimedDefaultStreamAnalyzer;
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double inf = std::numeric_limits<double>::infinity();
    for (double freq : {0.0, -1.0, nan, inf})
        check(invalid_geometry([&] { T a(16, 5, freq, 0.25); }), "invalid counter frequency");
    for (double base : {nan, inf, -inf})
        check(invalid_geometry([&] { T a(16, 5, 1024.0, base); }), "invalid counter baseline");
    for (std::uint32_t w : {0u, 7u, 17u})
        check(invalid_geometry([&] { T a(w, 5, 1024.0, 0.25); }), "invalid timed width");
    for (std::uint32_t h : {0u, 4u})
        check(invalid_geometry([&] { T a(16, h, 1024.0, 0.25); }), "invalid timed height");
    const auto ticks = [](std::size_t i) { return static_cast<std::int64_t>(256 + i * 32); };
    const auto stamp = [](std::size_t i) { return 0.0625 + 0.015625 * static_cast<double>(i); };
    std::array<Frame, kFrames> baseline{};
    {
        T a(16, 5, 1024.0, 0.25);
        check(a.start_engine(256), "baseline startup");
        for (std::size_t i = 0; i < kFrames; ++i) {
            auto p = a.push(frames[i], ticks(i), stamp(i));
            check(p.has_value(), "timed baseline accepted"); baseline[i] = *p;
        }
    }
    T reused(16, 5, 1024.0, 0.25);
    check(reused.start_engine(256), "first seed");
    check(reused.start_engine(256), "re-seed while no frames accepted");
    for (std::size_t i = 0; i < kFrames; ++i) {
        auto p = reused.push(frames[i], ticks(i), stamp(i));
        check(p.has_value() && same_frame(*p, baseline[i]), "timed reference run");
    }
    const auto clock_after_run = reused.clock_state();
    check(!reused.start_engine(1000, 2.0), "cannot re-seed after accepted frames");
    check(same_clock(clock_after_run, reused.clock_state()), "failed re-seed preserves clock");
    reused.reset();
    reused.reset();
    check(reused.frame_count() == 0 && same_clock(clock_after_run, reused.clock_state()),
          "repeated timed reset clears history only");
    check(reused.start_engine(400, 0.375), "seed allowed again after reset with zero frames");
    const auto seeded = reused.clock_state();
    check(!reused.start_engine(400, nan), "nonfinite startup timestamp rejected");
    check(same_clock(seeded, reused.clock_state()) && reused.frame_count() == 0,
          "rejected startup preserves clock and count");
    auto first = reused.push(frames[0], 400, 0.375);
    check(first.has_value() && first->frame_index == 0, "stream can restart after reset");
    const auto clock_now = reused.clock_state();
    check(!reused.push(wrong, 500, 0.5).has_value(), "wrong timed geometry rejected");
    check(!reused.push(frames[1], 500, nan).has_value(), "NaN timed stamp rejected");
    check(!reused.push(frames[1], 500, inf).has_value(), "infinite timed stamp rejected");
    check(same_clock(clock_now, reused.clock_state()) && reused.frame_count() == 1,
          "rejected timed calls preserve clock and stream");
    auto second = reused.push(frames[1], 432, 0.390625);
    check(second.has_value() && second->frame_index == 1, "timed stream usable after rejections");
}
} // namespace

int main() {
    try {
        std::array<vp::Bgr24Frame, kFrames> frames = {
            make_frame(16, 5, 0, 0x12345678u), make_frame(16, 5, 1, 0x23456789u),
            make_frame(16, 5, 2, 0x3456789au), make_frame(16, 5, 3, 0x456789abu),
            make_frame(16, 5, 4, 0x56789abcu), make_frame(16, 5, 5, 0x6789abcdu)};
        const vp::Bgr24Frame wrong = make_frame(8, 5, 0, 0x77777777u);
        check(!vp::Bgr24Frame::copy(nullptr, 0, 0, 0).has_value(), "zero frame rejected");
        check(!vp::Bgr24Frame::copy(frames[0].data(), 239, 16, 5).has_value(), "short frame rejected");
        check(!vp::Bgr24Frame::copy(frames[0].data(), std::numeric_limits<std::size_t>::max(),
                                    0xffffffffu, 0xffffffffu).has_value(), "overflow frame rejected");
        default_lifecycle(frames, wrong);
        timed_lifecycle(frames, wrong);
        std::cout << "PASS lifecycle_limits checks=" << checks
                  << " invalid_geometry_rejected=true oversized_rejected=true "
                     "repeated_reset_idempotent=true reuse_after_reset_exact=true "
                     "rejected_calls_atomic=true independent_reference_exact=true\n";
        return 0;
    } catch (const Failure& f) {
        std::cerr << "FAIL lifecycle_limits " << f.text << " checks=" << checks << '\n';
        return 1;
    } catch (const std::exception& e) {
        std::cerr << "FAIL lifecycle_limits unexpected " << e.what() << '\n';
        return 1;
    }
}
