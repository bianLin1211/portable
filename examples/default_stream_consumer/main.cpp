#include <vibra/default_stream.hpp>
#include <vibra/frame.hpp>

#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <vector>

// Framework-neutral consumer of the installed vibra::portable target.  The
// pixels below are synthetic: this is an API/usage smoke example, not a native
// golden-data reproduction.
int main() {
    using namespace vibra::portable;
    constexpr std::uint32_t width = 640;
    constexpr std::uint32_t height = 480;
    constexpr std::size_t frame_count = 12;

    std::vector<std::uint8_t> pixels(
        static_cast<std::size_t>(width) * height * 3);
    DefaultStreamAnalyzer analyzer(width, height);

    for (std::size_t i = 0; i < frame_count; ++i) {
        for (std::uint32_t y = 0; y < height; ++y) {
            for (std::uint32_t x = 0; x < width; ++x) {
                const std::size_t at =
                    (static_cast<std::size_t>(y) * width + x) * 3;
                pixels[at] = static_cast<std::uint8_t>(
                    (x * 3 + y * 5 + i * 7) & 255);
                pixels[at + 1] = static_cast<std::uint8_t>(
                    (x * 5 + y * 2 + i * 11) & 255);
                pixels[at + 2] = static_cast<std::uint8_t>(
                    (x * 7 + y * 3 + i * 13) & 255);
            }
        }

        const auto frame = Bgr24Frame::copy(
            pixels.data(), pixels.size(), width, height);
        if (!frame) {
            std::cerr << "frame copy rejected\n";
            return 1;
        }
        const auto published =
            analyzer.push(*frame, 0.125 + static_cast<double>(i) * 0.03125);
        if (!published || published->frame_index != i ||
            analyzer.frame_count() != i + 1) {
            std::cerr << "stream push rejected at frame " << i << '\n';
            return 2;
        }

        std::cout << std::fixed << std::setprecision(6)
                  << "frame=" << published->frame_index
                  << " f1x_ratio=" << published->f1x_ratio
                  << " f1x_delta=" << published->f1x_delta
                  << " mean_current=" << published->mean_current
                  << " mean_respond=" << published->mean_respond
                  << " history_releases=" << published->f1x_history_releases
                  << " period=" << (published->period_publication ? 1 : 0)
                  << '\n';
    }

    FrameSpectrum128 spectrum{};
    if (!analyzer.analyze_spectrum(spectrum)) {
        std::cerr << "spectrum unavailable after stream warm-up\n";
        return 3;
    }
    std::cout << std::fixed << std::setprecision(6)
              << "spectrum_bins=" << kFrameSpectrumBins
              << " tension=" << spectrum.tension.f5x
              << " high_to_low=" << spectrum.tension.high_to_low_ratio
              << '\n';

    analyzer.reset();
    if (analyzer.frame_count() != 0 || analyzer.analyze_spectrum(spectrum)) {
        std::cerr << "reset did not restore empty history\n";
        return 4;
    }
    std::cout << "DEFAULT_STREAM_EXAMPLE_OK frames=" << frame_count << '\n';
    return 0;
}
