// R14.2 exploratory latency sampler for public portable stages. Not a library source.
#include "vibra/default_stream.hpp"
#include "vibra/f1x.hpp"
#include "vibra/frame.hpp"
#include "vibra/period_stats.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <numeric>
#include <string>
#include <thread>
#include <vector>

using Clock = std::chrono::steady_clock;
using namespace vibra::portable;

struct Samples {
    std::vector<double> us;
    double sink = 0.0;
    std::uint64_t pushes = 0;
    bool ok = false;
};

static std::vector<std::vector<float>> make_mono(const std::vector<Bgr24Frame>& frames) {
    std::vector<std::vector<float>> result;
    for (const auto& f : frames) result.push_back(mono_f32_from_bgr24(f));
    return result;
}

static Samples run_worker(const std::string& stage, const std::vector<Bgr24Frame>& frames,
                          const std::vector<std::vector<float>>& mono,
                          int reps, int warmup, bool evicted, std::uint32_t width, std::uint32_t height) {
    Samples out;
    const std::size_t frames_per_rep = frames.size();
    const std::size_t pixels = static_cast<std::size_t>(width) * height;
    std::vector<std::uint8_t> evictor(evicted ? 32u * 1024u * 1024u : 0u);
    auto evict = [&] { for (std::size_t i = 0; i < evictor.size(); i += 64) evictor[i] = static_cast<std::uint8_t>(i); };
    try {
        for (int r = 0; r < warmup + reps; ++r) {
            const bool measure = r >= warmup;
            if (stage == "mono_f32") {
                for (std::size_t k = 0; k < frames_per_rep; ++k) {
                    if (evicted) evict();
                    const auto a = Clock::now();
                    { const auto values = mono_f32_from_bgr24(frames[k]); out.sink += values[k]; }
                    const auto b = Clock::now();
                    if (measure) out.us.push_back(std::chrono::duration<double, std::micro>(b - a).count());
                }
            } else if (stage == "f1x_statistics") {
                std::vector<float> previous(pixels, 0.0f);
                for (std::size_t k = 0; k < frames_per_rep; ++k) {
                    if (evicted) evict();
                    F1xStatistics statistics;
                    const auto a = Clock::now();
                    const bool ok = f1x_statistics(mono[k].data(), previous.data(), width, height, statistics);
                    const auto b = Clock::now();
                    if (!ok) return out;
                    out.sink += statistics.sum_current;
                    if (measure) out.us.push_back(std::chrono::duration<double, std::micro>(b - a).count());
                }
            } else if (stage == "default_stream_push") {
                DefaultStreamAnalyzer analyzer(width, height);
                for (std::size_t k = 0; k < frames_per_rep; ++k) {
                    if (evicted) evict();
                    const auto a = Clock::now();
                    const auto result = analyzer.push(frames[k], 1.0 + static_cast<double>(k) * 0.04);
                    const auto b = Clock::now();
                    if (!result) return out;
                    if (measure) out.us.push_back(std::chrono::duration<double, std::micro>(b - a).count());
                    out.sink += static_cast<double>(result->frame_index);
                    ++out.pushes;
                }
            } else if (stage == "analyze_spectrum") {
                DefaultStreamAnalyzer analyzer(width, height);
                for (std::size_t k = 0; k < frames_per_rep; ++k)
                    if (!analyzer.push(frames[k], 1.0 + static_cast<double>(k) * 0.04)) return out;
                FrameSpectrum128 spectrum;
                if (!analyzer.analyze_spectrum(spectrum)) return out;
                for (std::size_t k = 0; k < frames_per_rep; ++k) {
                    if (evicted) evict();
                    FrameSpectrum128 result;
                    const auto a = Clock::now();
                    const bool ok = analyzer.analyze_spectrum(result);
                    const auto b = Clock::now();
                    if (!ok) return out;
                    out.sink += static_cast<double>(result.normalized_magnitude[0]) + static_cast<double>(result.histogram.normalized[0]);
                    if (measure) out.us.push_back(std::chrono::duration<double, std::micro>(b - a).count());
                }
            } else if (stage == "period_biquad_step") {
                PeriodBiquadTaps taps;
                taps.a0 = 1.0f;
                taps.b1 = -1.1429805f;
                taps.b2 = 0.4128016f;
                PeriodBiquadState state;
                for (std::size_t k = 0; k < frames_per_rep; ++k) {
                    const float input = static_cast<float>(std::sin(0.7 * static_cast<double>(k + static_cast<std::size_t>(r)) + 0.2));
                    if (evicted) evict();
                    const auto a = Clock::now();
                    const float y = period_biquad_step(input, taps, state);
                    const auto b = Clock::now();
                    out.sink += static_cast<double>(y);
                    if (measure) out.us.push_back(std::chrono::duration<double, std::micro>(b - a).count());
                }
            } else if (stage == "period_window_moments") {
                std::array<float, 100> values{};
                for (std::size_t i = 0; i < values.size(); ++i)
                    values[i] = static_cast<float>(std::sin(0.13 * static_cast<double>(i + static_cast<std::size_t>(r))) + 2.0);
                for (std::size_t k = 0; k < frames_per_rep; ++k) {
                    values[k] = static_cast<float>(std::sin(0.31 * static_cast<double>(k + static_cast<std::size_t>(r))) + 2.0);
                    if (evicted) evict();
                    const auto a = Clock::now();
                    const PeriodWindowMoments moments = period_window_moments(values.data(), values.size());
                    const auto b = Clock::now();
                    out.sink += static_cast<double>(moments.mean) + static_cast<double>(moments.stddev);
                    if (measure) out.us.push_back(std::chrono::duration<double, std::micro>(b - a).count());
                }
            } else if (stage == "period_tracker_update") {
                PeriodBiquadTaps taps;
                taps.a0 = 1.0f;
                taps.b1 = -1.1429805f;
                taps.b2 = 0.4128016f;
                PeriodTrackerState state;
                reset_period_tracker(state, 0.0);
                for (std::size_t k = 0; k < frames_per_rep; ++k) {
                    const float input = static_cast<float>(std::sin(0.7 * static_cast<double>(k + static_cast<std::size_t>(r)) + 0.2));
                    if (evicted) evict();
                    const auto a = Clock::now();
                    const auto publication = update_period_tracker(state, taps, input, 0.01 + static_cast<double>(k + 1) * 0.04);
                    const auto b = Clock::now();
                    if (publication) out.sink += static_cast<double>(publication->f8);
                    if (measure) out.us.push_back(std::chrono::duration<double, std::micro>(b - a).count());
                }
            } else {
                return out;
            }
        }
        out.ok = true;
    } catch (...) { out.ok = false; }
    return out;
}

static double percentile(const std::vector<double>& sorted, double fraction) {
    const std::size_t rank = static_cast<std::size_t>(std::ceil(fraction * static_cast<double>(sorted.size())));
    return sorted[std::max<std::size_t>(1, rank) - 1];
}

int main(int argc, char** argv) {
    int reps = 15, warmup = 2, workers = 4;
    std::uint32_t width = 640, height = 480;
    std::size_t frames_count = 16;
    if (argc > 1) reps = std::atoi(argv[1]);
    if (argc > 2) warmup = std::atoi(argv[2]);
    if (argc > 3) frames_count = static_cast<std::size_t>(std::atoi(argv[3]));
    if (argc > 6) workers = std::atoi(argv[6]);
    if (argc > 5) height = static_cast<std::uint32_t>(std::atoi(argv[5]));
    if (argc > 4) width = static_cast<std::uint32_t>(std::atoi(argv[4]));
    if (reps < 1 || reps > 1000 || warmup < 0 || warmup > 100 || frames_count < 1 || frames_count > 256 ||
        width < 8 || width % 8 || height < 5 || workers < 1 || workers > 8) {
        std::fputs("usage: benchmark_stages REPS(1..1000) WARMUP(0..100) FRAMES(1..256) WIDTH(mult8>=8) HEIGHT(>=5) WORKERS(1..8)\n", stderr);
        return 2;
    }
    const std::size_t pix = static_cast<std::size_t>(width) * height;
    std::vector<Bgr24Frame> frames;
    try {
        for (std::size_t k = 0; k < frames_count; ++k) {
            std::vector<std::uint8_t> pixels(pix * 3u);
            for (std::uint32_t y = 0; y < height; ++y) for (std::uint32_t x = 0; x < width; ++x) {
                auto* p = pixels.data() + (static_cast<std::size_t>(y) * width + x) * 3u;
                const int pattern = static_cast<int>((x * 3u + y * 5u + static_cast<std::uint32_t>(k) * 7u) % 256u);
                p[0] = static_cast<std::uint8_t>(pattern);
                p[1] = static_cast<std::uint8_t>((pattern * 3u + k) & 255u);
                p[2] = static_cast<std::uint8_t>((255u - static_cast<std::uint32_t>(pattern) + k) & 255u);
            }
            auto frame = Bgr24Frame::copy(pixels.data(), pixels.size(), width, height);
            if (!frame) return 3;
            frames.push_back(std::move(*frame));
        }
        const auto mono = make_mono(frames);
        const char* stages[] = {"mono_f32", "f1x_statistics", "period_biquad_step", "period_window_moments",
                                "period_tracker_update", "default_stream_push", "analyze_spectrum"};
        std::printf("R14_STAGE_CONFIG schema=r14.2-draft-1 library=vibra_portable clock=steady_clock width=%u height=%u frames_per_batch=%zu reps=%d warmup=%d workers=%d evict_bytes_per_worker=33554432\n", width, height, frames_count, reps, warmup, workers);
        for (const char* stage : stages) for (const bool evicted : {false, true}) for (const int instances : {1, workers}) {
            std::vector<Samples> results(static_cast<std::size_t>(instances));
            double wall_us = 0.0;
            if (instances == 1) {
                const auto a = Clock::now();
                results[0] = run_worker(stage, frames, mono, reps, warmup, evicted, width, height);
                const auto b = Clock::now();
                wall_us = std::chrono::duration<double, std::micro>(b - a).count();
            } else {
                std::atomic<int> ready{0};
                std::atomic<bool> go{false};
                std::vector<std::thread> threads;
                for (int t = 0; t < instances; ++t) threads.emplace_back([&, t] {
                    ++ready;
                    while (!go.load()) std::this_thread::yield();
                    results[static_cast<std::size_t>(t)] = run_worker(stage, frames, mono, reps, warmup, evicted, width, height);
                });
                while (ready.load() != instances) std::this_thread::yield();
                const auto a = Clock::now();
                go.store(true);
                for (auto& th : threads) th.join();
                const auto b = Clock::now();
                wall_us = std::chrono::duration<double, std::micro>(b - a).count();
            }
            std::vector<double> us;
            double sink = 0.0;
            std::uint64_t pushes = 0;
            bool ok = true;
            for (const auto& r : results) {
                if (!r.ok) ok = false;
                sink += r.sink;
                pushes += r.pushes;
                us.insert(us.end(), r.us.begin(), r.us.end());
            }
            if (!ok || us.empty()) { std::fprintf(stderr, "R14_STAGE_FAIL stage=%s instances=%d\n", stage, instances); return 4; }
            std::sort(us.begin(), us.end());
            const double mean = std::accumulate(us.begin(), us.end(), 0.0) / static_cast<double>(us.size());
            const double ops = static_cast<double>(us.size());
            const double aggregate_fps = ops / (wall_us / 1e6);
            const double implied_fps = static_cast<double>(instances) * 1e6 / mean;
            std::printf("R14_STAGE stage=%s cache=%s instances=%d samples=%zu harness_wall_us=%.3f harness_ops_per_s_wall=%.4f latency_implied_frame_ops_per_s=%.4f us_min=%.3f us_median=%.3f us_p95=%.3f us_max=%.3f us_mean=%.3f sink=%.6g pushes=%llu\n",
                stage, evicted ? "evict32MiB_before_each_call" : "warm_no_eviction", instances, us.size(), wall_us,
                aggregate_fps, implied_fps, us.front(), percentile(us, 0.50), percentile(us, 0.95), us.back(), mean,
                sink, static_cast<unsigned long long>(pushes));
            std::fflush(stdout);
        }
    } catch (...) { std::fputs("R14_STAGE_ERROR allocation_or_thread_failure\n", stderr); return 5; }
    return 0;
}
