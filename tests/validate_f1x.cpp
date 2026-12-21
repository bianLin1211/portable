#include "vibra/f1x.hpp"

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace {
std::uint32_t bits(float x) { std::uint32_t u; std::memcpy(&u, &x, 4); return u; }

bool read_bytes(const std::string& path, std::vector<unsigned char>& bytes) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return true;
}

bool read_f32(const std::string& path, std::vector<float>& values) {
    std::vector<unsigned char> bytes;
    if (!read_bytes(path, bytes) || bytes.size() % sizeof(float) != 0) return false;
    values.resize(bytes.size() / sizeof(float));
    std::memcpy(values.data(), bytes.data(), bytes.size());
    return true;
}

bool parse_hex(const std::string& text, std::uint32_t& out) {
    std::istringstream s(text);
    s >> std::hex >> out;
    return s && s.eof();
}

struct Expected {
    int width, height, call;
    std::uint32_t scalar[6];
    std::uint32_t centralVectors, peripheralVectors, respondLanes, evaluatedLanes;
};
}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: validate_f1x TESTDATA_DIR\n";
        return 64;
    }
    const std::string dir = std::string(argv[1]) + "/";
    std::ifstream in(dir + "native_f1x_vectors.tsv");
    if (!in) { std::cerr << "cannot open native vectors\n"; return 65; }
    std::string header;
    if (!std::getline(in, header)) return 65;
    std::vector<Expected> rows;
    std::string line;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        std::istringstream s(line);
        std::string cell[14];
        for (auto& c : cell) if (!std::getline(s, c, '\t')) { std::cerr << "bad row\n"; return 66; }
        std::string extra;
        if (std::getline(s, extra, '\t')) { std::cerr << "too many cells\n"; return 66; }
        Expected e{};
        e.width = std::stoi(cell[1]);
        e.height = std::stoi(cell[2]);
        e.call = std::stoi(cell[3]);
        for (int i = 0; i < 5; ++i)
            if (!parse_hex(cell[4 + i], e.scalar[i])) { std::cerr << "bad scalar bits\n"; return 66; }
        if (!parse_hex(cell[13], e.scalar[5])) { std::cerr << "bad ratio bits\n"; return 66; }
        e.centralVectors = std::stoul(cell[9]);
        e.peripheralVectors = std::stoul(cell[10]);
        e.respondLanes = std::stoul(cell[11]);
        e.evaluatedLanes = std::stoul(cell[12]);
        rows.push_back(e);
    }

    std::unordered_map<std::string, std::vector<std::string>> inputs = {
        {"real_frames", {dir + "native_luminance_gray_f0.f32",
                         dir + "native_luminance_color_f1.f32",
                         dir + "native_luminance_color_f1.f32",
                         dir + "native_luminance_gray_f0.f32"}},
        {"synthetic", {dir + "f1x_synth_a.f32", dir + "f1x_synth_b.f32",
                       dir + "f1x_synth_c.f32", dir + "f1x_synth_c.f32"}},
    };
    std::string currentCase;
    std::size_t currentCall = 0;
    std::vector<float> previous;
    std::vector<float> lastImage;
    int checked = 0;
    int mismatches = 0;
    for (const auto& e : rows) {
        // The expected rows are grouped; recover the case name from its width
        // and call position, and check the explicit call ordinal below.
        const std::string caseName = e.width == 640 ? "real_frames" : "synthetic";
        if (caseName != currentCase) {
            currentCase = caseName;
            currentCall = 0;
            previous.assign(static_cast<std::size_t>(e.width) * e.height, 0.0f);
        }
        if (e.call != static_cast<int>(currentCall)) {
            std::cerr << "non-contiguous call ordinal\n";
            return 66;
        }
        std::vector<float> image;
        const auto& names = inputs.at(caseName);
        if (!read_f32(names.at(currentCall), image) ||
            image.size() != static_cast<std::size_t>(e.width) * e.height) {
            std::cerr << "input fixture mismatch: " << caseName << " call " << currentCall << "\n";
            return 67;
        }
        vibra::portable::F1xStatistics s;
        if (!vibra::portable::f1x_statistics(image.data(), previous.data(), e.width, e.height, s)) {
            std::cerr << "portable kernel rejected valid input\n";
            return 68;
        }
        const float values[6] = {s.sum_current, s.sum_respond, s.sum_alive, s.sum_central,
                                 s.sum_peripheral, vibra::portable::f1x_ratio(s)};
        std::uint32_t got[6];
        for (int i = 0; i < 6; ++i) got[i] = bits(values[i]);
        const std::uint32_t counters[4] = {s.central_vectors, s.peripheral_vectors,
                                           s.respond_lanes, s.evaluated_lanes};
        bool ok = true;
        for (int i = 0; i < 6; ++i) {
            if (got[i] != e.scalar[i]) {
                ok = false;
                std::cerr << caseName << " call " << currentCall << " scalar " << i
                          << " expected=" << std::hex << std::uppercase << e.scalar[i]
                          << " got=" << got[i] << std::dec << "\n";
            }
        }
        for (int i = 0; i < 4; ++i) {
            const std::uint32_t expect = i == 0 ? e.centralVectors : i == 1 ? e.peripheralVectors
                                          : i == 2 ? e.respondLanes : e.evaluatedLanes;
            if (counters[i] != expect) {
                ok = false;
                std::cerr << caseName << " call " << currentCall << " counter " << i
                          << " expected=" << expect << " got=" << counters[i] << "\n";
            }
        }
        if (ok) {
            std::cout << "PASS f1x " << caseName << " call=" << currentCall
                      << " ratio_bits=" << std::hex << std::uppercase << got[5] << std::dec << "\n";
        } else {
            ++mismatches;
        }
        ++checked;
        ++currentCall;
        lastImage = std::move(image);
    }

    // State contract: every processed row holds the final current image, and
    // the four excluded boundary rows were never overwritten.
    bool stateOk = !previous.empty() && !lastImage.empty();
    if (stateOk) {
        int w = currentCase == "real_frames" ? 640 : 32;
        int h = currentCase == "real_frames" ? 480 : 8;
        for (int y = 0; y < h && stateOk; ++y) {
            for (int x = 0; x < w; ++x) {
                float expect = (y >= 2 && y < h - 2) ? lastImage[static_cast<std::size_t>(y) * w + x] : 0.0f;
                if (bits(previous[static_cast<std::size_t>(y) * w + x]) != bits(expect)) {
                    std::cerr << "state mismatch at " << x << "," << y << "\n";
                    stateOk = false;
                    break;
                }
            }
        }
    }
    if (!stateOk) ++mismatches;
    else std::cout << "PASS f1x previous-state update on evaluated rows, boundary rows preserved\n";

    std::vector<float> previousSentinel(7, 3.0f);
    float immutable[7]; std::memcpy(immutable, previousSentinel.data(), sizeof immutable);
    vibra::portable::F1xStatistics invalid;
    invalid.sum_current = 123.0f;
    const bool rejectSmall = !vibra::portable::f1x_statistics(lastImage.data(), previousSentinel.data(), 7, 7, invalid);
    const bool rejectNull = !vibra::portable::f1x_statistics(nullptr, previousSentinel.data(), 8, 8, invalid);
    const bool cleared = bits(invalid.sum_current) == 0 && invalid.respond_lanes == 0;
    const bool untouched = std::memcmp(previousSentinel.data(), immutable, sizeof immutable) == 0;
    vibra::portable::F1xStatistics none;
    const bool zeroRatio = bits(vibra::portable::f1x_ratio(none)) == 0;
    vibra::portable::F1xStatistics nonEvaluation;
    nonEvaluation.sum_alive = 7.0f;
    nonEvaluation.respond_lanes = 16;
    nonEvaluation.evaluated_lanes = 0;
    // Native publishes sum_alive / (+0x8a0 evaluated lanes). A nonzero
    // response-lane divisor alone must not make a zero-denominator ratio.
    const bool usesEvaluationDenominator = bits(vibra::portable::f1x_ratio(nonEvaluation)) == 0;
    if (!(rejectSmall && rejectNull && cleared && untouched && zeroRatio && usesEvaluationDenominator)) ++mismatches;

    std::cout << "PASS summary: native_f1x_calls=" << checked
              << " bit_exact_scalars=" << (mismatches == 0 ? checked * 6 : -1)
              << " multi_call_state=" << stateOk
              << " invalid_contract=" << (rejectSmall && rejectNull && cleared && untouched)
              << " zero_ratio=" << zeroRatio
              << " evaluation_denominator=" << usesEvaluationDenominator << "\n";
    return mismatches == 0 ? 0 : 1;
}
