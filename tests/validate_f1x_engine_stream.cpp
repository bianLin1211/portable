// End-to-end regression for one reconstructed branch of the native engine:
// 30 real BGR24 frames -> verified mono8 rule -> verified float32 pool layout
// -> default F1X statistics worker -> four published native float values.
//
// This does not load or link any vendor DLL. Expected values come from the
// native V10 Windows benchmark session in unified/baseline_fftraw.json.
#include "vibra/f1x.hpp"
#include "vibra/frame.hpp"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {
std::uint32_t bits(float x) {
    std::uint32_t u;
    std::memcpy(&u, &x, sizeof u);
    return u;
}

float from_bits(std::uint32_t u) {
    float x;
    std::memcpy(&x, &u, sizeof x);
    return x;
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
}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: validate_f1x_engine_stream TESTDATA_DIR\n";
        return 64;
    }
    const std::filesystem::path dataDir(argv[1]);
    std::ifstream manifest(dataDir / "native_f1x_stream_vectors.tsv");
    if (!manifest) {
        std::cerr << "cannot open native F1X stream manifest\n";
        return 65;
    }
    std::map<std::string, std::string> values;
    std::string line;
    std::getline(manifest, line);  // key<TAB>value
    if (line != "key\tvalue") {
        std::cerr << "invalid manifest header\n";
        return 66;
    }
    while (std::getline(manifest, line)) {
        if (line.empty()) continue;
        const auto tab = line.find('\t');
        if (tab == std::string::npos || !values.emplace(line.substr(0, tab), line.substr(tab + 1)).second) {
            std::cerr << "invalid manifest row\n";
            return 66;
        }
    }
    std::uint32_t expectedF1x = 0, expectedF1d = 0;
    std::uint32_t expectedMean = 0, expectedCurrent = 0;
    if (values.at("target_frame") != "30" || values.at("width") != "640" ||
        values.at("height") != "480" || values.at("sequence_frames") != "30" ||
        !parse_hex(values.at("final_f1x_bits"), expectedF1x) ||
        !parse_hex(values.at("final_f1d_bits"), expectedF1d) ||
        !parse_hex(values.at("final_mean_respond_bits"), expectedMean) ||
        !parse_hex(values.at("final_mean_current_bits"), expectedCurrent)) {
        std::cerr << "invalid native F1X stream manifest values\n";
        return 66;
    }

    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(dataDir / "f1x_engine_stream")) {
        if (entry.is_regular_file() && entry.path().extension() == ".bgr")
            files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());
    if (files.size() != 30) {
        std::cerr << "expected 30 input BGR frames, got " << files.size() << "\n";
        return 67;
    }

    constexpr std::size_t width = 640, height = 480;
    std::vector<float> previous(width * height, 0.0f);
    std::vector<unsigned char> bytes;
    float previousRatio = 0.0f;
    float frame28Ratio = 0.0f;
    float finalRatio = 0.0f;
    float finalDelta = 0.0f;
    float finalMeanRespond = 0.0f;
    float finalMeanCurrent = 0.0f;
    std::uint32_t finalAlive = 0, finalEvaluated = 0, finalRespondLanes = 0;

    for (std::size_t i = 0; i < files.size(); ++i) {
        std::ifstream in(files[i], std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        if (!in.eof() && in.fail()) {
            std::cerr << "cannot read input frame " << files[i] << "\n";
            return 68;
        }
        auto frame = vibra::portable::Bgr24Frame::copy(
            bytes.data(), bytes.size(), width, height);
        if (!frame) {
            std::cerr << "input is not a tightly packed 640x480 BGR24 frame: " << files[i] << "\n";
            return 68;
        }
        auto luminance = vibra::portable::mono_f32_from_bgr24(*frame);
        vibra::portable::F1xStatistics statistics;
        if (!vibra::portable::f1x_statistics(
                luminance.data(), previous.data(), width, height, statistics)) {
            std::cerr << "portable F1X rejected evaluated input at frame " << i << "\n";
            return 69;
        }
        const float ratio = vibra::portable::f1x_ratio(statistics);
        if (i == 28) frame28Ratio = ratio;
        if (i + 1 == files.size()) {
            volatile float roundedDelta = ratio - previousRatio;
            finalDelta = roundedDelta;
            finalRatio = ratio;
            volatile float mean = statistics.sum_respond /
                static_cast<float>(statistics.respond_lanes);
            finalMeanRespond = mean;
            volatile float meanCurrent = statistics.sum_current /
                static_cast<float>(statistics.evaluated_lanes > 1u
                                       ? statistics.evaluated_lanes : 1u);
            finalMeanCurrent = meanCurrent;
            finalAlive = static_cast<std::uint32_t>(statistics.sum_alive);
            finalEvaluated = statistics.evaluated_lanes;
            finalRespondLanes = statistics.respond_lanes;
        }
        previousRatio = ratio;
    }

    // Native F1D is the final publication minus the previous stored F1X.
    // Reconstructing that predecessor from two native outputs and comparing
    // it with our frame-28 state checks the cross-call history as well.
    volatile float previousNativeRegister = from_bits(expectedF1x) - from_bits(expectedF1d);
    const float impliedPreviousNative = previousNativeRegister;
    const bool ratioOk = bits(finalRatio) == expectedF1x;
    const bool deltaOk = bits(finalDelta) == expectedF1d;
    const bool meanOk = bits(finalMeanRespond) == expectedMean;
    const bool currentOk = bits(finalMeanCurrent) == expectedCurrent;
    const bool historyOk = bits(frame28Ratio) == bits(impliedPreviousNative);
    const bool lanesOk = finalEvaluated == 304640 && finalRespondLanes == 304640;

    std::cout << "native F1X stream: frames=" << files.size()
              << " width=" << width << " height=" << height
              << " final_f1x_bits=" << hex(bits(finalRatio))
              << " final_f1d_bits=" << hex(bits(finalDelta))
              << " mean_respond_bits=" << hex(bits(finalMeanRespond))
              << " mean_current_bits=" << hex(bits(finalMeanCurrent))
              << " frame28_f1x_bits=" << hex(bits(frame28Ratio))
              << " alive=" << finalAlive
              << " evaluated_lanes=" << finalEvaluated << "\n";
    if (!(ratioOk && deltaOk && meanOk && currentOk && historyOk && lanesOk)) {
        if (!ratioOk) std::cerr << "F1X expected " << hex(expectedF1x) << " got " << hex(bits(finalRatio)) << "\n";
        if (!deltaOk) std::cerr << "F1D expected " << hex(expectedF1d) << " got " << hex(bits(finalDelta)) << "\n";
        if (!meanOk) std::cerr << "mean respond expected " << hex(expectedMean) << " got " << hex(bits(finalMeanRespond)) << "\n";
        if (!currentOk) std::cerr << "mean current expected " << hex(expectedCurrent) << " got " << hex(bits(finalMeanCurrent)) << "\n";
        if (!historyOk) std::cerr << "frame-28 history mismatch\n";
        if (!lanesOk) std::cerr << "unexpected lane totals\n";
        return 1;
    }
    std::cout << "PASS raw_bgr24_frames=30 published_native_floats=4 bit_exact=true cross_call_history=true\n";
    return 0;
}
