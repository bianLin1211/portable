// Raw BGR24 frames plus only host counter ticks and a video timestamp enter the
// portable clock + default stream. Compare every accepted frame with one
// native forward run's scheduler/ProcDT boundary records.
#include "vibra/timed_default_stream.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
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

double double_from_bits(std::uint64_t raw) {
    double value = 0.0;
    std::memcpy(&value, &raw, sizeof(value));
    return value;
}

float float_from_bits(std::uint32_t raw) {
    float value = 0.0f;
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

bool same_clock(const EngineFrameClock& a, const EngineFrameClock& b) {
    return bits(a.counter_frequency) == bits(b.counter_frequency) &&
           bits(a.baseline_counter_seconds) == bits(b.baseline_counter_seconds) &&
           bits(a.measured_counter_seconds) == bits(b.measured_counter_seconds) &&
           bits(a.offset_seconds) == bits(b.offset_seconds) &&
           bits(a.previous_timestamp) == bits(b.previous_timestamp) &&
           bits(a.elapsed_seconds) == bits(b.elapsed_seconds);
}

template <typename Constructor>
bool invalid_throws(Constructor&& constructor) {
    try {
        constructor();
    } catch (const std::invalid_argument&) {
        return true;
    }
    return false;
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: validate_timed_default_stream TESTDATA_DIR\n";
        return 64;
    }
    const fs::path dataDir(argv[1]);
    std::ifstream input(dataDir / "native_timed_stream_vectors.tsv");
    if (!input) return 65;

    bool sawClock = false;
    double frequency = 0.0, baseline = 0.0;
    std::int64_t startupTicks = 0;
    double startupTimestamp = 0.0;
    std::uint64_t startupMeasuredBits = 0;
    std::vector<std::vector<std::string>> rows;
    std::string line;
    while (std::getline(input, line)) {
        if (line.empty() || line[0] == '#') continue;
        auto cells = columns(line);
        if (cells[0] == "clock") {
            if (sawClock || cells.size() != 7 || cells[6] != "61") return 66;
            sawClock = true;
            frequency = double_from_bits(hex64(cells[1]));
            baseline = double_from_bits(hex64(cells[2]));
            startupTicks = static_cast<std::int64_t>(std::stoll(cells[3]));
            startupTimestamp = double_from_bits(hex64(cells[4]));
            startupMeasuredBits = hex64(cells[5]);
        } else if (!cells.empty() &&
                   cells[0].find_first_not_of("0123456789") == std::string::npos) {
            rows.push_back(std::move(cells));
        }
    }
    if (!sawClock || rows.size() != 61) return 66;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (rows[i].size() != 10 || std::stoull(rows[i][0]) != i ||
                (rows[i][5] != "0" && rows[i][5] != "1")) return 66;
    }

    std::vector<fs::path> frames;
    for (const auto& entry :
         fs::directory_iterator(dataDir / "f1x_engine_stream")) {
        if (entry.is_regular_file() && entry.path().extension() == ".bgr")
            frames.push_back(entry.path());
    }
    std::sort(frames.begin(), frames.end());
    if (frames.size() != 30) return 67;

    constexpr std::uint32_t width = 640, height = 480;
    TimedDefaultStreamAnalyzer timed(width, height, frequency, baseline);
    bool ok = true;
    if (bits(timed.clock_state().counter_frequency) != bits(frequency) ||
            bits(timed.clock_state().baseline_counter_seconds) != bits(baseline) ||
            !timed.start_engine(startupTicks, startupTimestamp) ||
            bits(timed.clock_state().measured_counter_seconds) != startupMeasuredBits ||
            bits(timed.clock_state().offset_seconds) != startupMeasuredBits ||
            bits(timed.clock_state().elapsed_seconds) != startupMeasuredBits ||
            bits(timed.clock_state().previous_timestamp) != bits(startupTimestamp)) {
        std::cerr << "FAIL native startup clock seed\n";
        ok = false;
    }
    std::size_t accepted = 0, elapsedExact = 0, inputExact = 0;
    std::size_t presenceExact = 0, retainedExact = 0, publications = 0;
    std::vector<unsigned char> bytes;
    PeriodPublication reported{};

    for (std::size_t i = 0; i < rows.size(); ++i) {
        const auto& row = rows[i];
        std::ifstream in(frames[i % frames.size()], std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(in),
                     std::istreambuf_iterator<char>());
        if (!in.eof() && in.fail()) return 68;
        auto frame = Bgr24Frame::copy(bytes.data(), bytes.size(), width, height);
        if (!frame) return 68;

        const double timestamp = double_from_bits(hex64(row[2]));
        const double expectedElapsed = double_from_bits(hex64(row[3]));
        const std::int64_t ticks = static_cast<std::int64_t>(std::stoll(row[1]));
        const auto published = timed.push(*frame, ticks, timestamp);
        if (!published || published->frame_index != i ||
                timed.frame_count() != i + 1 ||
                bits(timed.clock_state().elapsed_seconds) != bits(expectedElapsed) ||
                bits(timed.clock_state().previous_timestamp) != bits(timestamp)) {
            std::cerr << "FAIL timed frame " << i << " clock/acceptance\n";
            ok = false;
            continue;
        }
        ++accepted;
        ++elapsedExact;
        if (bits(published->f1x_ratio) != hex32(row[4])) {
            std::cerr << "FAIL timed frame " << i << " F1X input\n";
            ok = false;
        } else {
            ++inputExact;
        }
        if (published->period_publication.has_value() != (row[5] == "1")) {
            std::cerr << "FAIL timed frame " << i << " publication presence\n";
            ok = false;
        } else {
            ++presenceExact;
        }
        if (published->period_publication) {
            ++publications;
            reported = *published->period_publication;
        }
        const float fields[4] = {reported.f6, reported.f7, reported.f8, reported.f9};
        for (std::size_t k = 0; k < 4; ++k) {
            if (bits(fields[k]) != hex32(row[6 + k])) {
                std::cerr << "FAIL timed frame " << i << " retained field " << k << "\n";
                ok = false;
            } else {
                ++retainedExact;
            }
        }
        const auto& kept = timed.stream().last_period_publication();
        if (bits(kept.f6) != bits(reported.f6) || bits(kept.f7) != bits(reported.f7) ||
                bits(kept.f8) != bits(reported.f8) || bits(kept.f9) != bits(reported.f9)) {
            std::cerr << "FAIL timed frame " << i << " getter retained values\n";
            ok = false;
        }
        // F1X frame zero bootstraps; each subsequent accepted F1X ratio enters
        // the history once, so frame i has i releases and rotation i.
        if (published->f1x_history_releases != i ||
                timed.stream().fft_history().rotation != i ||
                timed.stream().fft_history().primed != (i != 0)) {
            std::cerr << "FAIL timed frame " << i << " history progression\n";
            ok = false;
        }
    }
    if (accepted != 61 || elapsedExact != 61 || inputExact != 61 ||
            presenceExact != 61 || retainedExact != 244 || publications != 11) {
        ok = false;
    }

    // Constructor validation happens before any frame is supplied.
    bool invalidOk = true;
    invalidOk &= invalid_throws([] { TimedDefaultStreamAnalyzer x(16, 8, 0.0, 0.0); });
    invalidOk &= invalid_throws([] { TimedDefaultStreamAnalyzer x(16, 8, -1000.0, 0.0); });
    invalidOk &= invalid_throws([] { TimedDefaultStreamAnalyzer x(16, 8, std::numeric_limits<double>::infinity(), 0.0); });
    invalidOk &= invalid_throws([] { TimedDefaultStreamAnalyzer x(16, 8, std::numeric_limits<double>::quiet_NaN(), 0.0); });
    invalidOk &= invalid_throws([] { TimedDefaultStreamAnalyzer x(16, 8, 1000.0, std::numeric_limits<double>::infinity()); });
    invalidOk &= invalid_throws([] { TimedDefaultStreamAnalyzer x(16, 8, 1000.0, std::numeric_limits<double>::quiet_NaN()); });
    invalidOk &= invalid_throws([] { TimedDefaultStreamAnalyzer x(12, 8, 1000.0, 0.0); });
    if (!invalidOk) {
        std::cerr << "FAIL constructor validation\n";
        ok = false;
    }

    // Rollback, native rewind-offset semantics, and reset retaining the clock.
    TimedDefaultStreamAnalyzer guarded(16, 8, 1000.0, 0.0);
    std::vector<unsigned char> validBytes(16u * 8u * 3u, 0u);
    std::vector<unsigned char> otherBytes(8u * 8u * 3u, 0u);
    auto valid = Bgr24Frame::copy(validBytes.data(), validBytes.size(), 16, 8);
    auto other = Bgr24Frame::copy(otherBytes.data(), otherBytes.size(), 8, 8);
    if (!valid || !other) return 70;
    bool guardOk = true;

    // Native startup advances the clock once. Without that explicit seed, a
    // normal first frame on a fresh clock behaves differently; with it, the
    // retained startup offset is used by that frame.
    TimedDefaultStreamAnalyzer seeded(16, 8, 1000.0, 0.0);
    const EngineFrameClock freshClock = seeded.clock_state();
    guardOk &= !seeded.start_engine(1000, std::numeric_limits<double>::quiet_NaN()) &&
               same_clock(seeded.clock_state(), freshClock);
    guardOk &= seeded.start_engine(1000, 0.0) &&
               seeded.clock_state().measured_counter_seconds == 1.0 &&
               seeded.clock_state().offset_seconds == 1.0 &&
               seeded.clock_state().elapsed_seconds == 1.0 &&
               seeded.clock_state().previous_timestamp == 0.0;
    // Re-seeding is intentional and only allowed before stream frames exist.
    guardOk &= seeded.start_engine(2000, 0.0) &&
               seeded.clock_state().measured_counter_seconds == 2.0 &&
               seeded.clock_state().offset_seconds == 2.0 &&
               seeded.clock_state().previous_timestamp == 0.0;
    const auto seededFrame = seeded.push(*valid, 2500, 0.1);
    guardOk &= seededFrame.has_value() &&
               seeded.clock_state().measured_counter_seconds == 2.5 &&
               seeded.clock_state().offset_seconds == 2.0 &&
               seeded.clock_state().elapsed_seconds == 2.1;
    const EngineFrameClock seededAfter = seeded.clock_state();
    guardOk &= !seeded.start_engine(3000, 0.0) &&
               same_clock(seeded.clock_state(), seededAfter);

    const auto g0 = guarded.push(*valid, 1000, 5.0);
    const EngineFrameClock afterFirst = guarded.clock_state();
    if (!g0 || !(afterFirst.elapsed_seconds == 6.0) ||
            !(afterFirst.offset_seconds == 1.0) || guarded.frame_count() != 1) guardOk = false;

    guardOk &= !guarded.push(*other, 1200, 5.1);
    guardOk &= !guarded.push(*valid, 1200, std::numeric_limits<double>::quiet_NaN());
    guardOk &= !guarded.push(*valid, 1000, 4.9);  // rewind -> elapsed 5.9 < 6.0
    guardOk &= same_clock(guarded.clock_state(), afterFirst);
    guardOk &= guarded.frame_count() == 1 && guarded.stream().fft_history().rotation == 0;

    const auto acceptedLater = guarded.push(*valid, 1100, 5.1);
    const EngineFrameClock afterSecond = guarded.clock_state();
    if (!acceptedLater || !(afterSecond.elapsed_seconds == 6.1) ||
            !(afterSecond.measured_counter_seconds == 1.1) ||
            !(afterSecond.offset_seconds == 1.0) ||
            !(afterSecond.previous_timestamp == 5.1) || guarded.frame_count() != 2) guardOk = false;

    guarded.reset();
    const EngineFrameClock retainedClock = afterSecond;
    guardOk &= same_clock(guarded.clock_state(), retainedClock);
    guardOk &= guarded.frame_count() == 0 && !guarded.stream().fft_history().primed &&
               guarded.stream().fft_history().rotation == 0 &&
               guarded.stream().last_period_publication().f6 == 0.0f &&
               guarded.stream().period_state().bank.total_writes() == 0;
    // The retained previous timestamp (5.1) makes 5.0 a backward timestamp:
    // the clock resets its offset to the newly measured 1.2 seconds. This is
    // also evidence that reset() did not rewind the owned clock.
    const auto afterReset = guarded.push(*valid, 1200, 5.0);
    if (!afterReset || !(guarded.clock_state().elapsed_seconds == 6.2) ||
            !(guarded.clock_state().measured_counter_seconds == 1.2) ||
            !(guarded.clock_state().offset_seconds == 1.2) ||
            !(guarded.clock_state().previous_timestamp == 5.0) ||
            guarded.frame_count() != 1) guardOk = false;

    // A backward timestamp with a new measured counter resets the offset.
    TimedDefaultStreamAnalyzer rewind(16, 8, 1000.0, 0.0);
    guardOk &= rewind.push(*valid, 1000, 5.0).has_value();
    const auto back = rewind.push(*valid, 2000, 4.5);
    guardOk &= back.has_value() && rewind.clock_state().offset_seconds == 2.0 &&
               rewind.clock_state().elapsed_seconds == 6.5 &&
               rewind.clock_state().previous_timestamp == 4.5 && rewind.frame_count() == 2;

    // A positive-but-tiny finite frequency can overflow to a non-finite elapsed
    // value. The stream rejects it and the clock remains at its initial state.
    TimedDefaultStreamAnalyzer overflow(16, 8, std::numeric_limits<double>::min(), 0.0);
    const EngineFrameClock initialOverflow = overflow.clock_state();
    guardOk &= !overflow.start_engine(std::numeric_limits<std::int64_t>::max(), 1.0);
    guardOk &= same_clock(overflow.clock_state(), initialOverflow);
    guardOk &= !overflow.push(*valid, std::numeric_limits<std::int64_t>::max(), 1.0);
    guardOk &= same_clock(overflow.clock_state(), initialOverflow) && overflow.frame_count() == 0;

    // Repeated inputs may legitimately have zero F1X delta; they still advance
    // stream history when timing is valid, and reset does not mean invalid.
    guardOk &= afterReset->frame_index == 0 && afterReset->f1x_history_releases == 0;
    if (!guardOk) {
        std::cerr << "FAIL transaction/clock/reset contracts\n";
        ok = false;
    }

    if (!ok) return 1;
    std::cout << "PASS timed_default_stream frames=" << accepted
              << " elapsed_bits=" << elapsedExact << "/61"
              << " f1x_input_bits=" << inputExact << "/61"
              << " publication_presence=" << presenceExact << "/61"
              << " publications=" << publications
              << " retained_report_bits=" << retainedExact << "/244"
              << " history_progression=true transaction_and_clock_controls=true\n";
    return 0;
}
