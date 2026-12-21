// One stateful portable analyzer fed only by raw BGR24 frames and captured
// native engine timestamps. The same stream is checked against independent
// native FFT/F5X traces and the recorded ProcDT call journal.
#include "vibra/default_stream.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace vibra::portable;

namespace {

std::uint32_t bits(float value) {
    std::uint32_t raw = 0;
    std::memcpy(&raw, &value, sizeof(raw));
    return raw;
}

std::uint32_t hex32(const std::string& text) {
    std::uint32_t value = 0;
    std::istringstream in(text);
    in >> std::hex >> value;
    return value;
}

std::uint64_t hex64(const std::string& text) {
    std::uint64_t value = 0;
    std::istringstream in(text);
    in >> std::hex >> value;
    return value;
}

double double_from_bits(std::uint64_t raw) {
    double value = 0.0;
    std::memcpy(&value, &raw, sizeof(value));
    return value;
}

std::vector<std::string> columns(const std::string& line) {
    std::vector<std::string> cells;
    std::istringstream row(line);
    std::string cell;
    while (std::getline(row, cell, '\t')) cells.push_back(cell);
    return cells;
}

struct SpectrumExpected {
    std::string name;
    std::uint32_t rotation = 0;
    std::uint32_t f5x = 0;
    std::uint32_t ratio = 0;
    std::array<std::uint32_t, 128> raw{};
    std::array<std::uint32_t, 64> spectrum{};
};

bool valid_geometry_rejected(std::uint32_t width, std::uint32_t height) {
    try {
        DefaultStreamAnalyzer invalid(width, height);
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: validate_default_stream TESTDATA_DIR\n";
        return 64;
    }
    const fs::path dataDir(argv[1]);

    std::ifstream periodInput(dataDir / "native_period_vectors.tsv");
    if (!periodInput) return 65;
    std::vector<std::string> coeffs;
    std::vector<std::vector<std::string>> calls;
    std::string line;
    while (std::getline(periodInput, line)) {
        if (line.empty() || line[0] == '#') continue;
        auto cells = columns(line);
        if (cells[0] == "coeffs") coeffs = std::move(cells);
        else if (!cells[0].empty() &&
                 cells[0].find_first_not_of("0123456789") == std::string::npos)
            calls.push_back(std::move(cells));
    }
    if (coeffs.size() != 6 || calls.size() != 50) return 66;
    for (std::size_t i = 0; i < calls.size(); ++i)
        if (calls[i].size() != 19 || std::stoul(calls[i][0]) != i) return 66;

    std::ifstream spectrumInput(dataDir / "native_frame_spectrum_vectors.tsv");
    if (!spectrumInput) return 67;
    std::vector<SpectrumExpected> spectra;
    while (std::getline(spectrumInput, line)) {
        if (line.empty() || line[0] == '#') continue;
        const auto f = columns(line);
        if (f.size() != 197 || f[1] != "128") return 68;
        SpectrumExpected e;
        e.name = f[0];
        std::istringstream rotationInput(f[2]);
        if (!(rotationInput >> std::dec >> e.rotation) || !rotationInput.eof() ||
            e.rotation == 0 || e.rotation >= 128) return 68;
        e.f5x = hex32(f[3]);
        e.ratio = hex32(f[4]);
        for (std::size_t i = 0; i < e.raw.size(); ++i) {
            e.raw[i] = hex32(f[5 + i]);
        }
        for (std::size_t i = 0; i < e.spectrum.size(); ++i) {
            e.spectrum[i] = hex32(f[5 + e.raw.size() + i]);
        }
        spectra.push_back(std::move(e));
    }
    if (spectra.size() != 4) return 68;

    std::vector<fs::path> frames;
    for (const auto& entry :
         fs::directory_iterator(dataDir / "f1x_engine_stream")) {
        if (entry.is_regular_file() && entry.path().extension() == ".bgr")
            frames.push_back(entry.path());
    }
    std::sort(frames.begin(), frames.end());
    if (frames.size() != 30) return 69;

    constexpr std::uint32_t width = 640, height = 480;
    constexpr std::size_t nativeProcCalls = 50, totalFrames = 60;
    DefaultStreamAnalyzer stream(width, height);
    const PeriodBiquadTaps taps = stream.observed_period_taps();
    const float coefficients[5] = {taps.a0, taps.a1, taps.a2, taps.b1, taps.b2};
    for (std::size_t i = 0; i < 5; ++i)
        if (bits(coefficients[i]) != hex32(coeffs[i + 1])) return 70;

    std::vector<unsigned char> bytes;
    PeriodPublication retained{};
    std::size_t procInputsExact = 0;
    std::size_t reportedFieldsExact = 0, publications = 0;
    std::size_t spectralRowsMatched = 0, spectrumEntriesExact = 0;
    std::size_t spectralScalarExact = 0, rawEntriesExact = 0;
    std::size_t thirtyFrameFieldsExact = 0;
    const double lastCapturedTime = double_from_bits(hex64(calls.back()[1]));
    bool ok = true;

    for (std::size_t i = 0; i < totalFrames; ++i) {
        const fs::path& path = frames[i % frames.size()];
        std::ifstream in(path, std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(in),
                     std::istreambuf_iterator<char>());
        if (!in.eof() && in.fail()) return 71;
        auto frame = Bgr24Frame::copy(bytes.data(), bytes.size(), width, height);
        if (!frame) return 71;
        const double time = i < nativeProcCalls
            ? double_from_bits(hex64(calls[i][1]))
            : lastCapturedTime + 0.1 * static_cast<double>(i + 1 - nativeProcCalls);
        const auto published = stream.push(*frame, time);
        if (!published || published->frame_index != i) {
            std::cerr << "FAIL stream rejected frame " << i << "\n";
            ok = false;
            break;
        }

        // The 30-input native publication fixture covers the additional
        // scalar fields exposed by this wrapper.
        if (i == 29) {
            const std::uint32_t actual[4] = {
                bits(published->f1x_ratio), bits(published->f1x_delta),
                bits(published->mean_respond), bits(published->mean_current)};
            const std::uint32_t expected[4] = {
                0x3BE13CAAu, 0x3B420B2Eu, 0x3D3A4F6Bu, 0x42DC2A52u};
            for (std::size_t k = 0; k < 4; ++k) {
                if (actual[k] == expected[k]) {
                    ++thirtyFrameFieldsExact;
                } else {
                    std::cerr << "FAIL 30-frame scalar field " << k << "\n";
                    ok = false;
                }
            }
            if (static_cast<std::uint32_t>(published->f1x.sum_alive) != 2094u ||
                published->f1x.evaluated_lanes != 304640u) {
                std::cerr << "FAIL 30-frame F1X lane counts\n";
                ok = false;
            }
        }

        if (i < nativeProcCalls) {
            const auto& row = calls[i];
            if (bits(published->f1x_ratio) != hex32(row[2])) {
                std::cerr << "FAIL F1X ratio at call " << i << "\n";
                ok = false;
            } else {
                ++procInputsExact;
            }
            if (published->period_publication.has_value() != (row[18] == "1")) {
                std::cerr << "FAIL ProcDT publication at call " << i << "\n";
                ok = false;
            }
            if (published->period_publication) {
                ++publications;
                retained = *published->period_publication;
            }
            const float fields[4] = {retained.f6, retained.f7, retained.f8, retained.f9};
            for (std::size_t k = 0; k < 4; ++k) {
                if (bits(fields[k]) != hex32(row[14 + k])) {
                    std::cerr << "FAIL ProcDT field " << k << " at call " << i << "\n";
                    ok = false;
                } else {
                    ++reportedFieldsExact;
                }
            }
            if (i + 1 == nativeProcCalls) {
                const auto& saved = stream.last_period_publication();
                if (bits(saved.f6) != bits(retained.f6) ||
                    bits(saved.f7) != bits(retained.f7) ||
                    bits(saved.f8) != bits(retained.f8) ||
                    bits(saved.f9) != bits(retained.f9)) {
                    std::cerr << "FAIL retained publication mismatch\n";
                    ok = false;
                }
            }
        }

        if (i == 43 || i == 50 || i == 59) {
            FrameSpectrum128 analyzed;
            if (!stream.analyze_spectrum(analyzed) ||
                published->f1x_history_releases != i ||
                stream.fft_history().rotation != static_cast<std::size_t>(i)) {
                std::cerr << "FAIL spectrum history at frame " << i << "\n";
                ok = false;
                continue;
            }
            for (const auto& expected : spectra) {
                if (expected.rotation != static_cast<std::uint32_t>(i)) continue;
                std::size_t rawMatches = 0, spectrumMatches = 0;
                for (std::size_t k = 0; k < expected.raw.size(); ++k)
                    if (bits(stream.fft_history().samples[k]) == expected.raw[k])
                        ++rawMatches;
                for (std::size_t k = 0; k < expected.spectrum.size(); ++k)
                    if (bits(analyzed.normalized_magnitude[k]) == expected.spectrum[k])
                        ++spectrumMatches;
                rawEntriesExact += rawMatches;
                spectrumEntriesExact += spectrumMatches;
                const bool f5xOk = bits(analyzed.tension.f5x) == expected.f5x;
                const bool ratioOk =
                    bits(analyzed.tension.high_to_low_ratio) == expected.ratio;
                spectralScalarExact += (f5xOk ? 1u : 0u) + (ratioOk ? 1u : 0u);
                if (rawMatches != expected.raw.size() ||
                    spectrumMatches != expected.spectrum.size() ||
                    !f5xOk || !ratioOk) {
                    std::cerr << "FAIL spectrum row " << expected.name << "\n";
                    ok = false;
                } else {
                    ++spectralRowsMatched;
                }
            }
        }
    }

    if (stream.frame_count() != totalFrames || procInputsExact != 50 ||
        publications != 8 || reportedFieldsExact != 200 ||
        spectralRowsMatched != 4 || rawEntriesExact != 512 ||
        spectrumEntriesExact != 256 || spectralScalarExact != 8 ||
        thirtyFrameFieldsExact != 4) ok = false;

    // Invalid calls must be transactional; reset must clear both chains.
    if (!valid_geometry_rejected(12, 8) ||
        !valid_geometry_rejected(16, 4) ||
        !valid_geometry_rejected(0, 8)) return 72;
    DefaultStreamAnalyzer guarded(16, 8);
    FrameSpectrum128 empty;
    empty.tension.f5x = 1.0f;
    if (guarded.analyze_spectrum(empty) || bits(empty.tension.f5x) != 0) {
        std::cerr << "FAIL unprimed spectrum contract\n";
        ok = false;
    }
    std::vector<unsigned char> small(8u * 8u * 3u, 0u);
    std::vector<unsigned char> valid(16u * 8u * 3u, 0u);
    auto wrongFrame = Bgr24Frame::copy(small.data(), small.size(), 8, 8);
    auto okFrame = Bgr24Frame::copy(valid.data(), valid.size(), 16, 8);
    if (!wrongFrame || !okFrame) return 73;
    if (guarded.push(*wrongFrame, 1.0) || guarded.push(*okFrame, std::numeric_limits<double>::quiet_NaN()) ||
        guarded.frame_count() != 0 || guarded.fft_history().primed) {
        std::cerr << "FAIL invalid input mutated stream\n";
        ok = false;
    }
    const auto first = guarded.push(*okFrame, 1.0);
    if (!first || first->frame_index != 0 || first->f1x_history_releases != 0 ||
        guarded.fft_history().primed || first->period_publication.has_value()) {
        std::cerr << "FAIL fresh stream bootstrap\n";
        ok = false;
    }
    if (guarded.push(*okFrame, 1.0) || guarded.push(*okFrame, 0.5) ||
        guarded.push(*wrongFrame, 2.0) || guarded.frame_count() != 1 ||
        guarded.fft_history().primed) {
        std::cerr << "FAIL rejected pushes changed state\n";
        ok = false;
    }
    const auto second = guarded.push(*okFrame, 1.1);
    if (!second || second->frame_index != 1 || second->f1x_history_releases != 1 ||
        !guarded.fft_history().primed || guarded.fft_history().rotation != 1) {
        std::cerr << "FAIL second frame did not advance history\n";
        ok = false;
    }
    FrameSpectrum128 zeroHistory;
    if (!guarded.analyze_spectrum(zeroHistory)) {
        std::cerr << "FAIL primed zero history analysis\n";
        ok = false;
    }
    guarded.reset();
    if (guarded.frame_count() != 0 || guarded.fft_history().primed ||
        guarded.fft_history().rotation != 0 ||
        guarded.last_period_publication().f6 != 0.0f ||
        guarded.period_state().bank.total_writes() != 0 ||
        guarded.analyze_spectrum(empty) || bits(empty.tension.f5x) != 0) {
        std::cerr << "FAIL reset contract\n";
        ok = false;
    }

    if (!ok) return 1;
    std::cout << "PASS default_stream raw_bgr_frames=" << totalFrames
              << " recomputed_procdt_inputs=" << procInputsExact << "/50"
              << " publications=" << publications
              << " reported_fields=" << reportedFieldsExact << "/200"
              << " spectral_rows=" << spectralRowsMatched << "/4"
              << " raw_entries=" << rawEntriesExact << "/512"
              << " spectrum_entries=" << spectrumEntriesExact << "/256"
              << " spectral_scalars=" << spectralScalarExact << "/8"
              << " thirty_frame_fields=" << thirtyFrameFieldsExact << "/4"
              << " invalid_and_reset_contracts=true\n";
    return 0;
}
