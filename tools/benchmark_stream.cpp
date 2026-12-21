// R14.1 measurement harness for the public BGR24 default stream. Not a library source.
#include "vibra/default_stream.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <numeric>
#include <string>
#include <vector>

using Clock = std::chrono::steady_clock;
using vibra::portable::Bgr24Frame;
using vibra::portable::DefaultStreamAnalyzer;

int main(int argc, char** argv) {
    int reps = 7, warmup = 2, frames = 64;
    std::uint32_t width = 640, height = 480;
    std::size_t evict = 32u * 1024u * 1024u;
    if (argc > 1) reps = std::atoi(argv[1]);
    if (argc > 2) warmup = std::atoi(argv[2]);
    if (argc > 3) width = static_cast<std::uint32_t>(std::atoi(argv[3]));
    if (argc > 4) height = static_cast<std::uint32_t>(std::atoi(argv[4]));
    if (argc > 5) frames = std::atoi(argv[5]);
    if (reps < 5 || warmup < 1 || width < 8 || width % 8 || height < 5 || frames < 1 || frames > 4096) {
        std::fputs("usage: benchmark_stream REPS(>=5) WARMUP(>=1) WIDTH(>=8,multiple8) HEIGHT(>=5) FRAMES(1..4096)\n", stderr);
        return 2;
    }
    const std::size_t bytes = static_cast<std::size_t>(width) * height * 3u;
    std::vector<std::uint8_t> pixels(bytes);
    std::vector<Bgr24Frame> inputs;
    try {
        for (int k = 0; k < frames; ++k) {
            for (std::uint32_t y = 0; y < height; ++y) for (std::uint32_t x = 0; x < width; ++x) {
                auto* p = pixels.data() + (static_cast<std::size_t>(y) * width + x) * 3u;
                const int pattern = static_cast<int>((x * 3u + y * 5u + static_cast<std::uint32_t>(k) * 7u) % 256u);
                p[0] = static_cast<std::uint8_t>(pattern);
                p[1] = static_cast<std::uint8_t>((pattern * 3 + k) & 255);
                p[2] = static_cast<std::uint8_t>((255 - pattern + k) & 255);
            }
            auto frame = Bgr24Frame::copy(pixels.data(), bytes, width, height);
            if (!frame) return 3;
            inputs.push_back(std::move(*frame));
        }
    } catch (...) { return 3; }
    std::vector<std::uint8_t> evictor(evict);
    auto prepare = [&] { for (std::size_t i = 0; i < evictor.size(); i += 64) evictor[i] = static_cast<std::uint8_t>(i); };
    struct Row { std::string mode; std::vector<double> us; };
    std::vector<Row> rows(2);
    rows[0].mode = "warm"; rows[1].mode = "evicted";
    try {
        for (int w = 0; w < warmup; ++w) {
            DefaultStreamAnalyzer a(width, height);
            for (int k = 0; k < frames; ++k) if (!a.push(inputs[static_cast<std::size_t>(k)], 1.0 + k * 0.04)) return 4;
        }
        for (int r = 0; r < reps; ++r) for (auto& row : rows) {
            if (row.mode == "evicted") prepare();
            DefaultStreamAnalyzer a(width, height);
            const auto start = Clock::now();
            for (int k = 0; k < frames; ++k) if (!a.push(inputs[static_cast<std::size_t>(k)], 1.0 + k * 0.04)) return 4;
            const auto stop = Clock::now();
            row.us.push_back(std::chrono::duration<double, std::micro>(stop - start).count());
        }
    } catch (...) { return 5; }
    auto emit = [&](Row& r) {
        std::sort(r.us.begin(), r.us.end());
        const double median = r.us[r.us.size() / 2];
        const double p95 = r.us[std::min(r.us.size() - 1, static_cast<std::size_t>(std::ceil(0.95 * r.us.size()) - 1))];
        const double mean = std::accumulate(r.us.begin(), r.us.end(), 0.0) / r.us.size();
        std::printf("BENCH mode=%s reps=%d warmup=%d width=%u height=%u frames=%d frame_bytes=%zu hot_input_bytes=%zu evict_bytes=%zu total_us_median=%.3f total_us_min=%.3f total_us_p95=%.3f total_us_max=%.3f total_us_mean=%.3f mpix_per_s_median=%.4f\n",
            r.mode.c_str(), reps, warmup, width, height, frames, bytes, frames * bytes, evictor.size(), median, r.us.front(), p95, r.us.back(), mean,
            (static_cast<double>(width) * height * frames / 1e6) / (median / 1e6));
    };
    std::printf("BENCH_CONFIG schema=r14-draft-1 clock=steady_clock timer_overhead=included process_scope=new-stream+T.copy per-trial\n");
    for (auto& row : rows) emit(row);
    return 0;
}
