// Raw BGR24 frames -> native-equivalent mono/F1X -> ProcDT filter/period/rings.
// The native journal supplies engine-clock timestamps as inputs; BGR frames
// are re-read and all ratios are recomputed by the portable library.
#include "vibra/f1x.hpp"
#include "vibra/frame.hpp"
#include "vibra/period_stats.hpp"

#include <algorithm>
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

using namespace vibra::portable;

namespace {
std::uint32_t bits(float value) {
    std::uint32_t raw = 0;
    std::memcpy(&raw, &value, sizeof(raw));
    return raw;
}

std::uint64_t bits(double value) {
    std::uint64_t raw = 0;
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

std::vector<std::string> columns(const std::string& line) {
    std::vector<std::string> cells;
    std::istringstream row(line);
    std::string cell;
    while (std::getline(row, cell, '\t')) cells.push_back(cell);
    return cells;
}

std::string hex(float value) {
    std::ostringstream out;
    out << std::hex << std::uppercase << std::setw(8) << std::setfill('0') << bits(value);
    return out.str();
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: validate_period_stream TESTDATA_DIR\n";
        return 64;
    }
    const std::filesystem::path dataDir(argv[1]);
    std::ifstream input(dataDir / "native_period_vectors.tsv");
    if (!input) return 65;
    std::vector<std::string> coeffs;
    std::vector<std::vector<std::string>> calls;
    std::string line;
    while (std::getline(input, line)) {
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

    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(
             dataDir / "f1x_engine_stream")) {
        if (entry.is_regular_file() && entry.path().extension() == ".bgr")
            files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());
    if (files.size() != 30) return 67;

    PeriodBiquadTaps taps{};
    const auto fx = [&](std::size_t i) {
        std::uint32_t raw = hex32(coeffs[i]);
        float value = 0.0f;
        std::memcpy(&value, &raw, sizeof(value));
        return value;
    };
    taps.a0 = fx(1);
    taps.a1 = fx(2);
    taps.a2 = fx(3);
    taps.b1 = fx(4);
    taps.b2 = fx(5);

    constexpr std::size_t width = 640, height = 480, callsPerFrame = 50;
    std::vector<float> previous(width * height, 0.0f);
    std::vector<unsigned char> bytes;
    PeriodTrackerState tracker{};
    const auto firstTime = [&]() {
        std::uint64_t raw = hex64(calls[0][1]);
        double value = 0.0;
        std::memcpy(&value, &raw, sizeof(value));
        return value;
    }();
    reset_period_tracker(tracker, firstTime);
    PeriodPublication reported{};
    std::size_t inputExact = 0, reportedExact = 0, publications = 0;
    bool ok = true;

    for (std::size_t i = 0; i < callsPerFrame; ++i) {
        const auto& row = calls[i];
        std::ifstream in(files[i % files.size()], std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(in),
                     std::istreambuf_iterator<char>());
        if (!in.eof() && in.fail()) return 68;
        auto frame = Bgr24Frame::copy(bytes.data(), bytes.size(), width, height);
        if (!frame) return 68;
        auto luminance = mono_f32_from_bgr24(*frame);
        F1xStatistics statistics;
        if (!f1x_statistics(luminance.data(), previous.data(), width, height,
                            statistics)) return 69;
        const float ratio = f1x_ratio(statistics);
        if (bits(ratio) != hex32(row[2])) {
            std::cerr << "FAIL BGR-derived F1X input call=" << i
                      << " expected=" << row[2] << " actual=" << hex(ratio) << "\n";
            ok = false;
        } else {
            ++inputExact;
        }

        std::uint64_t rawTime = hex64(row[1]);
        double time = 0.0;
        std::memcpy(&time, &rawTime, sizeof(time));
        if (i == 1) reset_period_statistics(tracker, time);
        const auto publication = update_period_tracker(tracker, taps, ratio, time);
        if (publication.has_value() != (row[18] == "1")) {
            std::cerr << "FAIL publication call=" << i << "\n";
            ok = false;
        }
        if (publication) {
            ++publications;
            reported = *publication;
        }
        const float fields[4] = {reported.f6, reported.f7, reported.f8, reported.f9};
        for (std::size_t k = 0; k < 4; ++k) {
            if (bits(fields[k]) != hex32(row[14 + k])) {
                std::cerr << "FAIL reported field=" << k << " call=" << i
                          << " expected=" << row[14 + k] << " actual=" << hex(fields[k]) << "\n";
                ok = false;
            } else {
                ++reportedExact;
            }
        }
    }
    if (inputExact != 50 || publications != 8 || reportedExact != 200) ok = false;
    if (!ok) return 1;
    std::cout << "PASS raw_bgr_to_procdt frames_processed=50 unique_frames=30"
              << " recomputed_F1X_inputs=50/50 publications=8"
              << " reported_native_fields=200/200 final_F6=" << hex(reported.f6)
              << " final_F7=" << hex(reported.f7) << " final_F8=" << hex(reported.f8)
              << " final_F9=" << hex(reported.f9) << "\n";
    return 0;
}
