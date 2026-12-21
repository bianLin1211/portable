// End-to-end check for the default measured stream:
// raw BGR24 frames -> float32 luminance -> default F1X statistic releases
// -> native-order 128-value signal ring -> FFT/magnitude/F5X.
//
// Expected ring contents, rotations and frequency results are frozen from
// separate native Windows x64 sessions. This executable loads no vendor DLL.
#include "vibra/f1x.hpp"
#include "vibra/f1x_ring.hpp"
#include "vibra/frame.hpp"
#include "vibra/frame_spectrum.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

namespace {
std::uint32_t bits(float x) {
    std::uint32_t u;
    std::memcpy(&u, &x, sizeof u);
    return u;
}

bool parse_hex(const std::string& s, std::uint32_t& out) {
    std::istringstream in(s);
    in >> std::hex >> out;
    return in && in.eof();
}

std::string hex(std::uint32_t value) {
    std::ostringstream out;
    out << std::hex << std::uppercase << std::setw(8) << std::setfill('0') << value;
    return out.str();
}

std::vector<std::string> split_tabs(const std::string& line) {
    std::vector<std::string> fields;
    std::size_t start = 0;
    for (;;) {
        const auto tab = line.find('\t', start);
        fields.push_back(line.substr(start, tab == std::string::npos ? tab : tab - start));
        if (tab == std::string::npos) return fields;
        start = tab + 1;
    }
}
}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: validate_f1x_spectrum_stream TESTDATA_DIR\n";
        return 64;
    }
    const std::filesystem::path dataDir(argv[1]);
    std::vector<std::filesystem::path> frames;
    for (const auto& entry : std::filesystem::directory_iterator(dataDir / "f1x_engine_stream")) {
        if (entry.is_regular_file() && entry.path().extension() == ".bgr")
            frames.push_back(entry.path());
    }
    std::sort(frames.begin(), frames.end());
    if (frames.size() != 30) {
        std::cerr << "expected 30 BGR input frames, got " << frames.size() << "\n";
        return 65;
    }

    constexpr std::size_t width = 640, height = 480;
    constexpr std::size_t samplesNeeded = 60;
    std::vector<float> previous(width * height, 0.0f);
    std::array<float, samplesNeeded> ratios{};
    std::vector<unsigned char> bytes;
    for (std::size_t i = 0; i < samplesNeeded; ++i) {
        const auto& path = frames[i % frames.size()];
        std::ifstream in(path, std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        if (!in.eof() && in.fail()) {
            std::cerr << "cannot read " << path << "\n";
            return 66;
        }
        auto frame = vibra::portable::Bgr24Frame::copy(
            bytes.data(), bytes.size(), width, height);
        if (!frame) {
            std::cerr << "invalid BGR input " << path << "\n";
            return 66;
        }
        const auto luminance = vibra::portable::mono_f32_from_bgr24(*frame);
        vibra::portable::F1xStatistics statistics;
        if (!vibra::portable::f1x_statistics(
                luminance.data(), previous.data(), width, height, statistics)) {
            std::cerr << "F1X kernel rejected frame " << i << "\n";
            return 67;
        }
        ratios[i] = vibra::portable::f1x_ratio(statistics);
    }

    // Ring contract checks: priming fills every slot with the first accepted
    // ratio; later values advance from slot 1, and wrap back to slot 0.
    vibra::portable::F1xRatioRing128 ring;
    vibra::portable::reset_f1x_ratio_ring(ring);
    if (ring.rotation != 0 || ring.primed) return 68;
    vibra::portable::push_f1x_ratio(ring, 0.25f);
    if (!ring.primed || ring.rotation != 1 ||
        !std::all_of(ring.samples.begin(), ring.samples.end(),
                     [](float v) { return v == 0.25f; })) return 68;
    vibra::portable::push_f1x_ratio(ring, 0.5f);
    if (ring.rotation != 2 || ring.samples[0] != 0.25f || ring.samples[1] != 0.5f) return 68;
    for (int i = 0; i < 126; ++i)
        vibra::portable::push_f1x_ratio(ring, 0.75f);
    if (ring.rotation != 0 || ring.samples[127] != 0.75f || ring.samples[0] != 0.25f) return 68;
    vibra::portable::push_f1x_ratio(ring, 1.0f);
    if (ring.rotation != 1 || ring.samples[0] != 1.0f) return 68;
    vibra::portable::reset_f1x_ratio_ring(ring);
    if (ring.rotation != 0 || ring.primed ||
        !std::all_of(ring.samples.begin(), ring.samples.end(),
                     [](float v) { return v == 0.0f; })) return 68;

    std::ifstream input(dataDir / "native_frame_spectrum_vectors.tsv");
    if (!input) {
        std::cerr << "cannot open native_frame_spectrum_vectors.tsv\n";
        return 69;
    }
    std::string line;
    std::size_t rows = 0, exactRaw = 0, exactSpectrum = 0, exactF5x = 0, exactRatio = 0;
    std::size_t totalRaw = 0, totalSpectrum = 0;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line[0] == '#') continue;
        const auto f = split_tabs(line);
        if (f.size() != 197 || f[1] != "128") {
            std::cerr << "invalid native spectrum row\n";
            return 70;
        }
        std::uint32_t rotation = 0, expectedF5x = 0, expectedRatio = 0;
        std::istringstream rotationInput(f[2]);
        if (!(rotationInput >> std::dec >> rotation) || !rotationInput.eof() ||
            !parse_hex(f[3], expectedF5x) ||
            !parse_hex(f[4], expectedRatio) || rotation == 0 || rotation >= 128) {
            std::cerr << "invalid native rotation/result fields\n";
            return 70;
        }
        std::array<std::uint32_t, 128> rawExpected{};
        std::array<std::uint32_t, 64> spectrumExpected{};
        for (std::size_t i = 0; i < rawExpected.size(); ++i)
            if (!parse_hex(f[5 + i], rawExpected[i])) return 70;
        for (std::size_t i = 0; i < spectrumExpected.size(); ++i)
            if (!parse_hex(f[5 + rawExpected.size() + i], spectrumExpected[i])) return 70;

        // Native capture starts its FFT history with ratios[1], the first
        // post-bootstrap release. Do not reinterpret ratios[0] as history.
        vibra::portable::reset_f1x_ratio_ring(ring);
        for (std::size_t i = 1; i <= rotation; ++i)
            vibra::portable::push_f1x_ratio(ring, ratios[i]);
        std::size_t rawMatches = 0;
        for (std::size_t i = 0; i < rawExpected.size(); ++i)
            if (bits(ring.samples[i]) == rawExpected[i]) ++rawMatches;
        exactRaw += rawMatches;
        totalRaw += rawExpected.size();

        vibra::portable::FrameSpectrum128 result;
        const bool ok = vibra::portable::analyze_frame_spectrum_128(
            ring.samples.data(), static_cast<std::ptrdiff_t>(ring.rotation), result);
        std::size_t spectrumMatches = 0;
        for (std::size_t i = 0; i < spectrumExpected.size(); ++i)
            if (bits(result.normalized_magnitude[i]) == spectrumExpected[i]) ++spectrumMatches;
        exactSpectrum += spectrumMatches;
        totalSpectrum += spectrumExpected.size();
        const bool f5xOk = bits(result.tension.f5x) == expectedF5x;
        const bool ratioOk = bits(result.tension.high_to_low_ratio) == expectedRatio;
        exactF5x += f5xOk ? 1u : 0u;
        exactRatio += ratioOk ? 1u : 0u;
        ++rows;
        std::cout << (ok && rawMatches == rawExpected.size() && spectrumMatches == spectrumExpected.size() &&
                      f5xOk && ratioOk ? "PASS" : "FAIL")
                  << " f1x_spectrum_stream " << f[0]
                  << " releases=" << rotation
                  << " rotation=" << ring.rotation
                  << " raw_exact=" << rawMatches << "/128"
                  << " spectrum_exact=" << spectrumMatches << "/64"
                  << " f5x=" << hex(bits(result.tension.f5x))
                  << " ratio=" << hex(bits(result.tension.high_to_low_ratio)) << "\n";
    }
    const bool all = rows == 4 && exactRaw == totalRaw && exactSpectrum == totalSpectrum &&
                     exactF5x == rows && exactRatio == rows;
    std::cout << "PASS summary: raw_bgr_stream_to_F5X native_traces=" << rows
              << " exact_raw_entries=" << exactRaw << "/" << totalRaw
              << " exact_spectrum_entries=" << exactSpectrum << "/" << totalSpectrum
              << " exact_f5x=" << exactF5x << "/" << rows
              << " exact_ratio=" << exactRatio << "/" << rows
              << " all_exact=" << (all ? "true" : "false") << "\n";
    return all ? 0 : 1;
}
