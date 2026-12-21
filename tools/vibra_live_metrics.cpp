// Caller-driven live integration bridge for the verified portable kernels.
// Each input record is little-endian float64 elapsed_seconds followed by one
// packed BGR24 frame. Output is the same 24-column TSV schema as the offline
// driver. This is not a camera backend, asynchronous scheduler or full report.
#include "vibra/default_stream.hpp"
#include "vibra/f6_report_factor_accumulator.hpp"
#include "vibra/f6f9_report_groups_candidate.hpp"
#include "vibra/histh_pipeline.hpp"
#include "f1x_map_dump.hpp"
#include "spectrum_dump.hpp"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <errno.h>
#include <iomanip>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace {
bool parse_u32(const std::string& text, std::uint32_t& value) {
    if (text.empty()) return false;
    errno = 0;
    char* end = nullptr;
    const unsigned long long parsed = std::strtoull(text.c_str(), &end, 10);
    if (errno != 0 || end != text.c_str() + text.size() ||
        parsed > std::numeric_limits<std::uint32_t>::max()) return false;
    value = static_cast<std::uint32_t>(parsed);
    return true;
}
void put_float(std::ostream& out, float value) {
    out << std::setprecision(std::numeric_limits<float>::max_digits10) << value;
}
int run(std::uint32_t width, std::uint32_t height,
        const std::string& spectrum_output, const std::string& map_output,
        const std::string& report_candidate_json,
        const std::string& report_groups_candidate_json,
        const std::string& histh_xml, const std::string& histh_metadata_json,
        double histh_max_fps) {
    using vibra::portable::Bgr24Frame;
    using vibra::portable::DefaultStreamAnalyzer;
    using vibra::portable::FrameSpectrum128;
    const std::size_t w = width, h = height;
    if (w == 0 || h == 0 || w > std::numeric_limits<std::size_t>::max() / h / 3u) {
        std::cerr << "invalid or overflowing image dimensions\n";
        return 2;
    }
    const std::size_t frame_bytes = w * h * 3u;
    DefaultStreamAnalyzer analyzer(width, height);
    analyzer.set_histh_max_fps(histh_max_fps);
    const auto histh_started = std::chrono::system_clock::now();
    vibra::portable::F6ReportFactorAccumulator report_candidate;
    vibra::portable::F6F9ReportGroupsAccumulator report_groups_candidate;
    std::unique_ptr<vibra::portable::tooling::F1xMapDumpWriter> map_dump;
    std::array<std::uint32_t, 256> map_lut{};
    std::vector<std::uint32_t> map_respond;
    std::vector<std::uint32_t> map_alive;
    vibra::portable::F1xMappedOutputs map_request{};
    if (!map_output.empty()) {
        map_dump = std::make_unique<vibra::portable::tooling::F1xMapDumpWriter>(
            map_output, width, height);
        for (std::size_t i = 0; i < map_lut.size(); ++i) {
            map_lut[i] = static_cast<std::uint32_t>(i);
        }
        map_respond.assign(w * h, 0u);
        map_alive.assign(w * h, 0u);
        map_request.lut = map_lut.data();
        map_request.respond_output = map_respond.data();
        map_request.alive_output = map_alive.data();
    }
    std::unique_ptr<vibra::portable::tooling::SpectrumDumpWriter> spectrum_dump;
    if (!spectrum_output.empty()) {
        spectrum_dump =
            std::make_unique<vibra::portable::tooling::SpectrumDumpWriter>(spectrum_output);
    }
    std::vector<std::uint8_t> bytes(frame_bytes);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    std::cout << "frame\ttime_s\tsum_current\tsum_respond\tsum_alive"
                 "\tsum_central\tsum_peripheral\tcentral_vectors"
                 "\tperipheral_vectors\trespond_lanes\tevaluated_lanes"
                 "\tf1x_ratio\tf1x_delta\tmean_current\tmean_respond"
                 "\tf1x_history_releases\tspectrum_ready\tf5x"
                 "\thigh_to_low_ratio\tperiod_published\tf6\tf7\tf8\tf9\n";
    std::cout.flush();
    if (!std::cout) return 3;
    std::uint64_t processed = 0;
    double previous_time = 0.0;
    for (;;) {
        std::uint8_t stamp[8];
        std::cin.read(reinterpret_cast<char*>(stamp), 8);
        const std::streamsize got_stamp = std::cin.gcount();
        if (got_stamp == 0) {
            if (std::cin.eof()) break;
            std::cerr << "input error before frame " << processed << '\n';
            return 3;
        }
        if (got_stamp != 8) {
            std::cerr << "truncated timestamp at frame " << processed << '\n';
            return 3;
        }
        double timestamp = 0.0;
        static_assert(sizeof(double) == sizeof(stamp), "IEEE-754 double expected");
        std::memcpy(&timestamp, stamp, sizeof(timestamp));
        if (!std::isfinite(timestamp) ||
            (processed != 0u && !(timestamp > previous_time))) {
            std::cerr << "timestamp is invalid or not increasing at frame "
                      << processed << '\n';
            return 3;
        }
        std::cin.read(reinterpret_cast<char*>(bytes.data()),
                      static_cast<std::streamsize>(frame_bytes));
        const std::streamsize got = std::cin.gcount();
        if (got != static_cast<std::streamsize>(frame_bytes)) {
            std::cerr << "truncated BGR frame at index " << processed
                      << ": got " << got << " bytes, expected " << frame_bytes << '\n';
            return 3;
        }
        const auto frame = Bgr24Frame::copy(bytes.data(), bytes.size(), width, height);
        if (!frame) {
            std::cerr << "cannot construct BGR24 frame " << processed << '\n';
            return 3;
        }
        const auto result = analyzer.push_with_mapped(
            *frame, timestamp, map_dump ? &map_request : nullptr);
        if (!result) {
            std::cerr << "default stream rejected frame " << processed << '\n';
            return 3;
        }
        if (map_dump) map_dump->append(processed, map_respond, map_alive);
        FrameSpectrum128 spectrum{};
        const bool ready = analyzer.analyze_spectrum(spectrum);
        if (ready && spectrum_dump) spectrum_dump->append(processed, spectrum);
        const float f5x = ready ? spectrum.tension.f5x : nan;
        const float ratio = ready ? spectrum.tension.high_to_low_ratio : nan;
        const bool period = result->period_publication.has_value();
        if (period) report_candidate.add_published(result->period_publication->f6);
        if (period) {
            report_groups_candidate.add_published(result->period_publication->f6,
                                                  result->period_publication->f9);
        }
        std::cout << processed << '\t'
                  << std::setprecision(std::numeric_limits<double>::max_digits10)
                  << timestamp << '\t';
        put_float(std::cout, result->f1x.sum_current);
        std::cout << '\t'; put_float(std::cout, result->f1x.sum_respond);
        std::cout << '\t'; put_float(std::cout, result->f1x.sum_alive);
        std::cout << '\t'; put_float(std::cout, result->f1x.sum_central);
        std::cout << '\t'; put_float(std::cout, result->f1x.sum_peripheral);
        std::cout << '\t' << result->f1x.central_vectors
                  << '\t' << result->f1x.peripheral_vectors
                  << '\t' << result->f1x.respond_lanes
                  << '\t' << result->f1x.evaluated_lanes << '\t';
        put_float(std::cout, result->f1x_ratio);
        std::cout << '\t'; put_float(std::cout, result->f1x_delta);
        std::cout << '\t'; put_float(std::cout, result->mean_current);
        std::cout << '\t'; put_float(std::cout, result->mean_respond);
        std::cout << '\t' << result->f1x_history_releases << '\t'
                  << (ready ? 1 : 0) << '\t'; put_float(std::cout, f5x);
        std::cout << '\t'; put_float(std::cout, ratio);
        std::cout << '\t' << (period ? 1 : 0) << '\t';
        put_float(std::cout, period ? result->period_publication->f6 : nan);
        std::cout << '\t'; put_float(std::cout, period ? result->period_publication->f7 : nan);
        std::cout << '\t'; put_float(std::cout, period ? result->period_publication->f8 : nan);
        std::cout << '\t'; put_float(std::cout, period ? result->period_publication->f9 : nan);
        std::cout << '\n'; std::cout.flush();
        if (!std::cout) return 3;
        previous_time = timestamp;
        ++processed;
    }
    if (spectrum_dump) spectrum_dump->finish();
    if (map_dump) map_dump->finish();
    if (!histh_xml.empty()) {
        const auto histh_finished = std::chrono::system_clock::now();
        vibra::portable::HisthMeasurementSnapshot snapshot{};
        vibra::portable::HisthWallClock started_clock{}, finished_clock{};
        std::string error;
        if (!analyzer.histh_snapshot(snapshot) ||
            !vibra::portable::format_histh_wallclock(histh_started, started_clock) ||
            !vibra::portable::format_histh_wallclock(histh_finished, finished_clock) ||
            !vibra::portable::write_histh_artifacts(
                snapshot, "7.0", started_clock, finished_clock,
                histh_xml, histh_metadata_json, error)) {
            std::cerr << "histH publication failed: "
                      << (error.empty() ? "upstream measurement unavailable" : error)
                      << '\n';
            return 4;
        }
    }
    if (!report_candidate_json.empty()) {
        const auto candidate = report_candidate.finish();
        if (!vibra::portable::write_f6_report_factor_candidate_json(
                candidate, report_candidate_json)) {
            std::cerr << "cannot write F6 report candidate JSON\n";
            return 4;
        }
    }
    if (!report_groups_candidate_json.empty()) {
        const auto candidate = report_groups_candidate.finish();
        if (!vibra::portable::write_report_groups_candidate_json(
                candidate, report_groups_candidate_json)) {
            std::cerr << "cannot write report groups candidate JSON\n";
            return 4;
        }
    }
    std::cerr << "vibra_live_metrics frames=" << processed
              << " width=" << width << " height=" << height
              << " histh_max_fps=" << histh_max_fps
              << " clock=caller_elapsed_seconds";
    std::cerr << " scope=f1x_frequency_period_only\n";
    return 0;
}
}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    std::uint32_t width = 0, height = 0;
    double histh_max_fps = 0.0;
    bool have_histh_max_fps = false;
    std::string spectrum_output, map_output, report_candidate_json,
        report_groups_candidate_json, histh_xml, histh_metadata_json;
    bool have_width = false, have_height = false;
    for (int i = 1; i < argc; ++i) {
        const std::string arg(argv[i]);
        if (arg == "--help" || arg == "-h") {
                std::cout << "Usage: vibra_live_metrics --width W --height H\n"
                         "  [--spectrum-output FILE] [--map-output FILE]\n"
                         "  [--histh-xml FILE --histh-metadata-json FILE]\n"
                         "  [--histh-max-fps RATE (0=unlimited, default 0)]\n"
                         "  [--report-candidate-json FILE]\n"
                         "  [--report-groups-candidate-json FILE]\n"
                         "  Optional report-candidate JSON is a non-native F6\n"
                         "  normalization candidate over published rows, not XML.\n"
                         "  Optional report-groups JSON applies R83 pair arithmetic to\n"
                         "  this portable stream; it is also not vendor XML.\n"
                         "  Optional map output retains the latest accepted F1X\n"
                         "  respond/alive uint32 maps with a caller identity LUT.\n"
                         "Read records: little-endian float64 elapsed_seconds + BGR24.\n";
            return 0;
        }
        if ((arg != "--width" && arg != "--height" && arg != "--spectrum-output" &&
             arg != "--map-output" && arg != "--report-candidate-json" &&
             arg != "--report-groups-candidate-json" &&
             arg != "--histh-xml" && arg != "--histh-metadata-json" &&
             arg != "--histh-max-fps") ||
            i + 1 >= argc) return 2;
        const std::string value = argv[++i];
        if (arg == "--width") {
            if (have_width || !parse_u32(value, width)) return 2;
            have_width = true;
        } else if (arg == "--height") {
            if (have_height || !parse_u32(value, height)) return 2;
            have_height = true;
        } else if (arg == "--spectrum-output") {
            if (!spectrum_output.empty() || value.empty()) return 2;
            spectrum_output = value;
        } else if (arg == "--map-output") {
            if (!map_output.empty() || value.empty()) return 2;
            map_output = value;
        } else if (arg == "--report-candidate-json") {
            if (!report_candidate_json.empty() || value.empty()) return 2;
            report_candidate_json = value;
        } else if (arg == "--report-groups-candidate-json") {
            if (!report_groups_candidate_json.empty() || value.empty()) return 2;
            report_groups_candidate_json = value;
        } else if (arg == "--histh-xml") {
            if (!histh_xml.empty() || value.empty()) return 2;
            histh_xml = value;
        } else if (arg == "--histh-metadata-json") {
            if (!histh_metadata_json.empty() || value.empty()) return 2;
            histh_metadata_json = value;
        } else if (arg == "--histh-max-fps") {
            if (have_histh_max_fps) return 2;
            errno = 0;
            char* end = nullptr;
            const double parsed = std::strtod(value.c_str(), &end);
            if (value.empty() || errno != 0 || end != value.c_str() + value.size() ||
                !std::isfinite(parsed) || parsed < 0.0) return 2;
            histh_max_fps = parsed;
            have_histh_max_fps = true;
        }
    }
    if (!have_width || !have_height) return 2;
    if (!map_output.empty() && map_output == spectrum_output) {
        std::cerr << "--map-output and --spectrum-output must be different files\n";
        return 2;
    }
    if (!report_candidate_json.empty() &&
        (report_candidate_json == map_output || report_candidate_json == spectrum_output)) {
        std::cerr << "--report-candidate-json must differ from diagnostic outputs\n";
        return 2;
    }
    if (!report_groups_candidate_json.empty() &&
        (report_groups_candidate_json == map_output ||
         report_groups_candidate_json == spectrum_output ||
         report_groups_candidate_json == report_candidate_json)) {
        std::cerr << "--report-groups-candidate-json must differ from other outputs\n";
        return 2;
    }
    if (histh_xml.empty() != histh_metadata_json.empty() ||
        (!histh_xml.empty() && (histh_xml == histh_metadata_json ||
         histh_xml == map_output || histh_xml == spectrum_output ||
         histh_metadata_json == map_output || histh_metadata_json == spectrum_output))) {
        std::cerr << "--histh-xml and --histh-metadata-json must be a distinct pair\n";
        return 2;
    }
    try {
        return run(width, height, spectrum_output, map_output, report_candidate_json,
                   report_groups_candidate_json, histh_xml, histh_metadata_json,
                   histh_max_fps);
    }
    catch (const std::bad_alloc&) { std::cerr << "out of memory\n"; return 3; }
    catch (...) { std::cerr << "unexpected failure\n"; return 3; }
}
